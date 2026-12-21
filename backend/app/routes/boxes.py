import asyncio
import hashlib
import json
import secrets
from typing import Any
from fastapi import APIRouter, Depends, HTTPException, Query, Request
from fastapi.responses import StreamingResponse
from pydantic import BaseModel, Field
from sqlalchemy.orm import Session

from app.database import SessionLocal, get_db
from app.models import Box, CodPaymentClaim, DeliveryEvent, Order, TelemetryLog
from app.mqtt_worker import ingest_event_payload, ingest_telemetry_payload
from app.routes.orders import WEIGHT_PRESETS, _serialize_order

router = APIRouter(prefix="/api/boxes", tags=["Boxes"])

ALLOWED_ACTIONS = {
    "SYNC_ORDERS",
    "SET_PIN_HASH",
    "REMOTE_UNLOCK",
    "REMOTE_COD_OVERRIDE",
    "REMOTE_REOPEN",
    "COD_PAID",
}


class BoxCommandRequest(BaseModel):
    action: str = Field(..., examples=["REMOTE_COD_OVERRIDE"])
    payload: dict[str, Any] = Field(default_factory=dict)


class PinUpdateRequest(BaseModel):
    pin: str = Field(..., min_length=4, max_length=8, examples=["258036"])


def _serialize_box(b: Box) -> dict:
    ho = b.homeowner
    return {
        "box_id": b.id,
        "complex_id": b.complex_id,
        "homeowner_name": ho.full_name if ho else "Resident",
        "apartment_unit": ho.apartment_unit if ho else "",
        "pin_configured": bool(ho and ho.pin_hash_hex),
        "status": b.status,
        "fsm_state": b.fsm_state,
        "weight_g": b.weight_g,
        "fill_pct": b.fill_pct,
        "hatch_closed": b.hatch_closed,
        "battery_v": b.battery_v,
        "rssi_dbm": b.rssi_dbm,
        "online": b.online,
        "last_seen_at": b.last_seen_at.isoformat() if b.last_seen_at else None,
    }


def _serialize_event(e: DeliveryEvent) -> dict:
    return {
        "event_uuid": e.event_uuid,
        "seq": e.seq,
        "type": e.event_type,
        "order_ids": e.order_ids,
        "delta_w_g": e.delta_w_g,
        "cod_lkr": e.cod_lkr,
        "qr_nonce": e.qr_nonce,
        "photo_key": e.photo_key,
        "detail": e.detail,
        "created_at": e.created_at.isoformat() if e.created_at else None,
    }


def _serialize_claim(c: CodPaymentClaim) -> dict:
    return {
        "nonce": c.nonce,
        "box_id": c.box_id,
        "batch_ref": c.batch_ref,
        "cod_lkr": c.cod_lkr,
        "delta_w_g": c.delta_w_g,
        "settlement_ref": c.settlement_ref,
        "status": c.status,
        "claimed_at": c.claimed_at.isoformat() if c.claimed_at else None,
    }


def _build_dashboard_snapshot(db: Session, box_id: str, mqtt_connected: bool) -> dict | None:
    box = db.get(Box, box_id)
    if not box:
        return None
    orders = (
        db.query(Order)
        .filter(Order.box_id == box_id)
        .order_by(Order.created_at.desc())
        .all()
    )
    events = (
        db.query(DeliveryEvent)
        .filter(DeliveryEvent.box_id == box_id)
        .order_by(DeliveryEvent.id.desc())
        .limit(40)
        .all()
    )
    claims = (
        db.query(CodPaymentClaim)
        .filter(CodPaymentClaim.box_id == box_id)
        .order_by(CodPaymentClaim.id.desc())
        .limit(30)
        .all()
    )
    return {
        "box": _serialize_box(box),
        "orders": [_serialize_order(o) for o in orders],
        "presets": WEIGHT_PRESETS,
        "events": [_serialize_event(e) for e in events],
        "claims": [_serialize_claim(c) for c in claims],
        "mqtt_connected": mqtt_connected,
    }


@router.get("")
def list_boxes(db: Session = Depends(get_db)):
    boxes = db.query(Box).order_by(Box.id.asc()).all()
    return {"boxes": [_serialize_box(b) for b in boxes]}


@router.get("/{box_id}")
def get_box(box_id: str, db: Session = Depends(get_db)):
    box = db.get(Box, box_id)
    if not box:
        raise HTTPException(status_code=404, detail="Box not found")
    return _serialize_box(box)


@router.get("/{box_id}/events")
def get_box_events(box_id: str, limit: int = Query(50, ge=1, le=200), db: Session = Depends(get_db)):
    if not db.get(Box, box_id):
        raise HTTPException(status_code=404, detail="Box not found")
    rows = (
        db.query(DeliveryEvent)
        .filter(DeliveryEvent.box_id == box_id)
        .order_by(DeliveryEvent.id.desc())
        .limit(limit)
        .all()
    )
    return {"events": [_serialize_event(e) for e in rows]}


@router.get("/{box_id}/claims")
def get_box_claims(box_id: str, limit: int = Query(50, ge=1, le=200), db: Session = Depends(get_db)):
    if not db.get(Box, box_id):
        raise HTTPException(status_code=404, detail="Box not found")
    rows = (
        db.query(CodPaymentClaim)
        .filter(CodPaymentClaim.box_id == box_id)
        .order_by(CodPaymentClaim.id.desc())
        .limit(limit)
        .all()
    )
    return {"claims": [_serialize_claim(c) for c in rows]}


@router.get("/{box_id}/dashboard")
def get_box_dashboard(box_id: str, request: Request, db: Session = Depends(get_db)):
    worker = getattr(request.app.state, "mqtt_worker", None)
    snap = _build_dashboard_snapshot(db, box_id, bool(worker and worker.connected))
    if snap is None:
        raise HTTPException(status_code=404, detail="Box not found")
    return snap


@router.get("/{box_id}/stream")
async def stream_box_dashboard(box_id: str, request: Request, once: bool = False):
    """Server-Sent Events (SSE) live feed for the Homeowner Web/PWA App."""
    with SessionLocal() as db:
        if not db.get(Box, box_id):
            raise HTTPException(status_code=404, detail="Box not found")

    async def event_generator():
        while True:
            if await request.is_disconnected():
                break
            worker = getattr(request.app.state, "mqtt_worker", None)
            with SessionLocal() as db:
                snap = _build_dashboard_snapshot(db, box_id, bool(worker and worker.connected))
            if snap is None:
                break
            yield f"event: snapshot\ndata: {json.dumps(snap)}\n\n"
            if once:
                break
            await asyncio.sleep(2.0)

    return StreamingResponse(
        event_generator(),
        media_type="text/event-stream",
        headers={
            "Cache-Control": "no-cache",
            "Connection": "keep-alive",
            "X-Accel-Buffering": "no",
        },
    )


@router.post("/{box_id}/pin")
def update_box_pin(box_id: str, body: PinUpdateRequest, request: Request, db: Session = Depends(get_db)):
    """Rotate the homeowner's 6-digit User-Known PIN using salted SHA-256 parity with ESP32-S3."""
    pin = body.pin.strip()
    if not (pin.isascii() and pin.isdigit() and 4 <= len(pin) <= 8):
        raise HTTPException(status_code=422, detail="PIN must be 4 to 8 ASCII digits (e.g. 258036)")

    box = db.get(Box, box_id)
    if not box:
        raise HTTPException(status_code=404, detail="Box not found")

    # Exact byte-for-byte parity with firmware/src/security_auth.cpp:
    # salt_hex = 16 random bytes (32 lowercase hex chars)
    # hash_hex = SHA256(f"{salt_hex}:{pin}") (64 lowercase hex chars)
    salt_hex = secrets.token_hex(16)
    hash_hex = hashlib.sha256(f"{salt_hex}:{pin}".encode("utf-8")).hexdigest()

    if box.homeowner:
        box.homeowner.pin_salt_hex = salt_hex
        box.homeowner.pin_hash_hex = hash_hex
        db.commit()

    mqtt_worker = request.app.state.mqtt_worker
    record = mqtt_worker.publish_box_command(
        complex_id=box.complex_id,
        box_id=box.id,
        action="SET_PIN_HASH",
        payload={"salt_hex": salt_hex, "hash_hex": hash_hex},
    )
    return {
        "box_id": box.id,
        "salt_hex": salt_hex,
        "hash_hex": hash_hex,
        "mqtt_cmd": record,
    }


@router.get("/{box_id}/telemetry")
def get_box_telemetry(box_id: str, limit: int = Query(50, ge=1, le=200), db: Session = Depends(get_db)):
    if not db.get(Box, box_id):
        raise HTTPException(status_code=404, detail="Box not found")
    rows = (
        db.query(TelemetryLog)
        .filter(TelemetryLog.box_id == box_id)
        .order_by(TelemetryLog.id.desc())
        .limit(limit)
        .all()
    )
    return {
        "telemetry": [
            {
                "seq": t.seq,
                "state": t.fsm_state,
                "weight_g": t.weight_g,
                "fill_pct": t.fill_pct,
                "hatch_closed": t.hatch_closed,
                "batt_v": t.battery_v,
                "rssi": t.rssi_dbm,
                "recorded_at": t.recorded_at.isoformat() if t.recorded_at else None,
            }
            for t in rows
        ]
    }


@router.post("/{box_id}/cmd")
def send_box_command(box_id: str, body: BoxCommandRequest, request: Request, db: Session = Depends(get_db)):
    box = db.get(Box, box_id)
    if not box:
        raise HTTPException(status_code=404, detail="Box not found")
    if body.action not in ALLOWED_ACTIONS:
        raise HTTPException(status_code=422, detail=f"Unsupported action '{body.action}'")

    mqtt_worker = request.app.state.mqtt_worker
    record = mqtt_worker.publish_box_command(box.complex_id, box.id, body.action, body.payload)
    return record


@router.post("/{box_id}/events")
def post_box_event_http(box_id: str, payload: dict[str, Any], db: Session = Depends(get_db)):
    """HTTP ingestion fallback (same QoS 1 UUID deduplication as MQTT)."""
    box = db.get(Box, box_id)
    if not box:
        raise HTTPException(status_code=404, detail="Box not found")
    inserted, status = ingest_event_payload(db, box.complex_id, box.id, payload)
    return {"inserted": inserted, "status": status}


@router.post("/{box_id}/telemetry")
def post_box_telemetry_http(box_id: str, payload: dict[str, Any], db: Session = Depends(get_db)):
    box = db.get(Box, box_id)
    if not box:
        raise HTTPException(status_code=404, detail="Box not found")
    ok = ingest_telemetry_payload(db, box.complex_id, box.id, payload)
    return {"ok": ok}
