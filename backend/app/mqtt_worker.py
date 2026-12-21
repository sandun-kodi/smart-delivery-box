import json
import logging
import uuid
from typing import Any, Callable, Optional

import paho.mqtt.client as mqtt
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session

from app.config import MQTT_ENABLED, MQTT_HOST, MQTT_PORT
from app.models import Box, DeliveryEvent, Order, TelemetryLog, utcnow

logger = logging.getLogger("smartbox.mqtt")


def ingest_telemetry_payload(db: Session, complex_id: str, box_id: str, payload: dict[str, Any]) -> bool:
    """Persist telemetry snapshot and update live Box state."""
    box = db.get(Box, box_id)
    if not box or box.complex_id != complex_id:
        logger.warning("Ignoring telemetry for unknown or mismatched tenant box_id=%s complex_id=%s", box_id, complex_id)
        return False

    fsm_state = str(payload.get("state", box.fsm_state or "IDLE"))
    weight_g = float(payload.get("weight_g", box.weight_g or 0.0))
    fill_pct = int(payload.get("fill_pct", box.fill_pct or 0))
    hatch_closed = bool(payload.get("hatch_closed", box.hatch_closed))
    batt_v = float(payload.get("batt_v", box.battery_v or 12.4))
    rssi = int(payload.get("rssi", box.rssi_dbm or -55))
    seq = int(payload.get("seq", 0))

    box.fsm_state = fsm_state
    box.weight_g = weight_g
    box.fill_pct = fill_pct
    box.hatch_closed = hatch_closed
    box.battery_v = batt_v
    box.rssi_dbm = rssi
    box.online = True
    box.last_seen_at = utcnow()

    if fsm_state == "TAMPER_ALERT":
        box.status = "TAMPER_ALERT"
    elif fsm_state == "MISMATCH_HOLD":
        box.status = "MISMATCH_HOLD"
    elif weight_g >= 30.0 or fill_pct >= 10:
        box.status = "OCCUPIED"
    else:
        box.status = "AVAILABLE"

    db.add(
        TelemetryLog(
            box_id=box.id,
            seq=seq,
            fsm_state=fsm_state,
            weight_g=weight_g,
            fill_pct=fill_pct,
            hatch_closed=hatch_closed,
            battery_v=batt_v,
            rssi_dbm=rssi,
        )
    )
    db.commit()
    return True


def ingest_event_payload(db: Session, complex_id: str, box_id: str, payload: dict[str, Any]) -> tuple[bool, str]:
    """
    Idempotently ingest a box event with MQTT QoS 1 deduplication via event_uuid.
    Returns (inserted, status_reason).
    """
    box = db.get(Box, box_id)
    if not box or box.complex_id != complex_id:
        return False, "unknown_or_wrong_complex"

    event_uuid = str(payload.get("event_uuid", "")).strip() or str(uuid.uuid4())
    existing = db.query(DeliveryEvent).filter(DeliveryEvent.event_uuid == event_uuid).first()
    if existing:
        return False, "duplicate_ignored"

    ev_type = str(payload.get("type", "UNKNOWN"))
    order_ids_raw = payload.get("order_ids", "")
    if isinstance(order_ids_raw, list):
        order_ids_str = ",".join(str(x) for x in order_ids_raw)
    else:
        order_ids_str = str(order_ids_raw)

    evt = DeliveryEvent(
        event_uuid=event_uuid,
        box_id=box.id,
        seq=int(payload.get("seq", 0)),
        event_type=ev_type,
        order_ids=order_ids_str,
        delta_w_g=int(payload.get("delta_w_g", 0)),
        cod_lkr=int(payload.get("cod_lkr", 0)),
        qr_nonce=str(payload.get("qr_nonce", "")),
        photo_key=str(payload.get("photo_key", "")),
        detail=str(payload.get("detail", "")),
    )
    db.add(evt)

    # Update Box & Order states based on event type
    box.online = True
    box.last_seen_at = utcnow()
    order_id_list = [oid.strip() for oid in order_ids_str.split(",") if oid.strip()]

    if ev_type == "BATCH_DELIVERY":
        box.status = "OCCUPIED"
        for oid in order_id_list:
            ord_obj = db.get(Order, oid)
            if ord_obj and ord_obj.box_id == box.id:
                ord_obj.status = "CONSUMED"
    elif ev_type == "WEIGHT_MISMATCH":
        box.status = "MISMATCH_HOLD"
        for oid in order_id_list:
            ord_obj = db.get(Order, oid)
            if ord_obj and ord_obj.box_id == box.id and ord_obj.status == "PENDING":
                ord_obj.status = "MISMATCH_HOLD"
    elif ev_type == "TAMPER_ALERT" or ev_type == "PIN_LOCKOUT_TAMPER":
        box.status = "TAMPER_ALERT"
    elif ev_type == "PARCELS_COLLECTED":
        box.status = "AVAILABLE" if int(payload.get("delta_w_g", 0)) < 30 else "OCCUPIED"

    try:
        db.commit()
        return True, "inserted"
    except IntegrityError:
        db.rollback()
        return False, "duplicate_ignored"


class MqttWorker:
    def __init__(self, session_factory: Callable[[], Session]):
        self._session_factory = session_factory
        self._client: Optional[mqtt.Client] = None
        self.connected: bool = False
        self.published_log: list[dict[str, Any]] = []

    def start(self) -> None:
        if not MQTT_ENABLED:
            logger.info("MQTT_ENABLED=false; running without broker connection.")
            return
        try:
            client = mqtt.Client(
                callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
                client_id=f"smartbox-backend-{uuid.uuid4().hex[:8]}",
            )
            client.on_connect = self._on_connect
            client.on_disconnect = self._on_disconnect
            client.on_message = self._on_message
            client.connect_async(MQTT_HOST, MQTT_PORT, keepalive=60)
            client.loop_start()
            self._client = client
            logger.info("MQTT worker started (connecting to %s:%s)", MQTT_HOST, MQTT_PORT)
        except Exception as exc:
            logger.warning("MQTT worker could not start (%s); REST API still fully operational.", exc)

    def stop(self) -> None:
        if self._client:
            try:
                self._client.loop_stop()
                self._client.disconnect()
            except Exception:
                pass
            self._client = None
            self.connected = False

    def _on_connect(self, client, userdata, flags, reason_code, properties=None):
        self.connected = (reason_code == 0)
        if self.connected:
            client.subscribe("fleet/+/box/+/telemetry", qos=0)
            client.subscribe("fleet/+/box/+/events", qos=1)
            logger.info("MQTT connected & subscribed to fleet/+/box/+/telemetry and /events")

    def _on_disconnect(self, client, userdata, disconnect_flags, reason_code, properties=None):
        self.connected = False

    def _on_message(self, client, userdata, msg):
        parts = msg.topic.split("/")
        if len(parts) != 5 or parts[0] != "fleet" or parts[2] != "box":
            return
        complex_id, box_id, channel = parts[1], parts[3], parts[4]
        try:
            payload = json.loads(msg.payload.decode("utf-8"))
            if not isinstance(payload, dict):
                logger.warning("Ignoring non-object JSON payload on topic %s", msg.topic)
                return
        except Exception:
            logger.warning("Invalid JSON on topic %s", msg.topic)
            return

        db = self._session_factory()
        try:
            if channel == "telemetry":
                ingest_telemetry_payload(db, complex_id, box_id, payload)
            elif channel == "events":
                ingest_event_payload(db, complex_id, box_id, payload)
        except Exception as exc:
            db.rollback()
            logger.warning("Failed to ingest MQTT message on %s: %s", msg.topic, exc)
        finally:
            db.close()

    def publish_box_command(self, complex_id: str, box_id: str, action: str, payload: dict[str, Any]) -> dict[str, Any]:
        topic = f"fleet/{complex_id}/box/{box_id}/cmd"
        envelope = {
            "cmd_uuid": str(uuid.uuid4()),
            "action": action,
            "payload": payload,
        }
        raw = json.dumps(envelope)
        sent = False
        if self._client and self.connected:
            info = self._client.publish(topic, raw, qos=1)
            sent = (info.rc == mqtt.MQTT_ERR_SUCCESS)

        record = {"topic": topic, "envelope": envelope, "published_to_broker": sent}
        self.published_log.append(record)
        if len(self.published_log) > 100:
            self.published_log.pop(0)
        return record
