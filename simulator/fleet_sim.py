"""
CO3060 Smart Parcel Drop-Box — 50-Node Virtual Apartment Fleet Simulator (EP-09)

Spawns N concurrent virtual ESP32-S3 drop-boxes alongside Box #14 (Wokwi),
publishing realistic telemetry (weight, compartment fill %, UPS battery
discharge/recovery, Wi-Fi RSSI) and delivery/mismatch/tamper events over MQTT
(with automatic HTTP fallback when Mosquitto is not running locally).

Usage:
    backend\\.venv\\Scripts\\python.exe simulator\\fleet_sim.py --boxes 50
    backend\\.venv\\Scripts\\python.exe simulator\\fleet_sim.py --boxes 50 --cycles 3
"""

import argparse
import asyncio
import json
import random
import socket
import time
import uuid
from dataclasses import dataclass, field
from typing import Any, Optional

import httpx

try:
    import paho.mqtt.client as mqtt
except ImportError:  # pragma: no cover
    mqtt = None


@dataclass
class VirtualBoxNode:
    box_id: str
    complex_id: str
    seq: int = 0
    fsm_state: str = "IDLE"
    weight_g: float = 0.0
    fill_pct: int = 0
    hatch_closed: bool = True
    battery_v: float = field(default_factory=lambda: round(random.uniform(11.6, 12.6), 2))
    discharging: bool = field(default_factory=lambda: random.random() < 0.25)
    rssi_dbm: int = field(default_factory=lambda: random.randint(-72, -46))
    alert_ticks_left: int = 0

    def step(self) -> tuple[dict[str, Any], Optional[dict[str, Any]]]:
        """Advance virtual node physics by one cycle and return (telemetry, optional_event)."""
        self.seq += 1
        event: Optional[dict[str, Any]] = None

        # Battery discharge / AC mains recharge cycle (3S 18650 pack: 10.8V - 12.6V)
        if self.discharging:
            self.battery_v = round(max(10.9, self.battery_v - random.uniform(0.08, 0.22)), 2)
            if self.battery_v <= 11.15:
                self.discharging = False  # AC mains restored
        else:
            self.battery_v = round(min(12.6, self.battery_v + random.uniform(0.05, 0.15)), 2)
            if self.battery_v >= 12.55 and random.random() < 0.08:
                self.discharging = True  # Simulate brief power cut on this unit

        # Slight Wi-Fi RSSI jitter
        self.rssi_dbm = max(-85, min(-42, self.rssi_dbm + random.randint(-2, 2)))

        # Resolve active alert states after a few ticks
        if self.alert_ticks_left > 0:
            self.alert_ticks_left -= 1
            if self.alert_ticks_left == 0:
                self.fsm_state = "IDLE"
                self.hatch_closed = True
        else:
            roll = random.random()
            if self.weight_g < 30.0:
                # Currently empty -> chance of delivery or tamper
                if roll < 0.22:
                    delta_w = random.randint(180, 3200)
                    is_cod = random.random() < 0.35
                    cod_lkr = random.choice([2500, 4800, 8500, 12500, 18900]) if is_cod else 0
                    self.weight_g = float(delta_w)
                    self.fill_pct = min(92, max(15, int(delta_w / 40) + random.randint(5, 18)))
                    self.fsm_state = "IDLE"
                    event = {
                        "event_uuid": str(uuid.uuid4()),
                        "seq": self.seq,
                        "type": "BATCH_DELIVERY",
                        "order_ids": f"DEX-SIM-{random.randint(100000, 999999)}",
                        "delta_w_g": delta_w,
                        "cod_lkr": cod_lkr,
                        "detail": f"Simulated verified drop ({delta_w}g)",
                    }
                elif roll < 0.25:
                    delta_w = random.randint(1800, 4200)
                    self.weight_g = float(delta_w)
                    self.fill_pct = min(95, max(25, int(delta_w / 45)))
                    self.fsm_state = "MISMATCH_HOLD"
                    self.alert_ticks_left = 3
                    event = {
                        "event_uuid": str(uuid.uuid4()),
                        "seq": self.seq,
                        "type": "WEIGHT_MISMATCH",
                        "order_ids": f"DEX-SIM-{random.randint(100000, 999999)}",
                        "delta_w_g": delta_w,
                        "cod_lkr": 9500,
                        "detail": f"Expected 150-400g, measured {delta_w}g (QR blocked)",
                    }
                elif roll < 0.265:
                    self.fsm_state = "TAMPER_ALERT"
                    self.alert_ticks_left = 2
                    event = {
                        "event_uuid": str(uuid.uuid4()),
                        "seq": self.seq,
                        "type": "TAMPER_ALERT",
                        "order_ids": "",
                        "delta_w_g": 0,
                        "cod_lkr": 0,
                        "detail": "MPU6050 shock spike (4.2g) detected",
                    }
            else:
                # Currently occupied -> chance homeowner collects parcels
                if roll < 0.28:
                    prev_w = int(self.weight_g)
                    self.weight_g = 0.0
                    self.fill_pct = 0
                    self.fsm_state = "IDLE"
                    event = {
                        "event_uuid": str(uuid.uuid4()),
                        "seq": self.seq,
                        "type": "PARCELS_COLLECTED",
                        "order_ids": "",
                        "delta_w_g": 0,
                        "cod_lkr": 0,
                        "detail": f"Homeowner collected {prev_w}g via PIN",
                    }

        telemetry = {
            "seq": self.seq,
            "state": self.fsm_state,
            "weight_g": round(self.weight_g, 1),
            "fill_pct": self.fill_pct,
            "hatch_closed": self.hatch_closed,
            "batt_v": self.battery_v,
            "rssi": self.rssi_dbm,
        }
        return telemetry, event


def _tcp_reachable(host: str, port: int, timeout: float = 0.8) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


class FleetPublisher:
    def __init__(
        self,
        api_url: str,
        mqtt_host: str,
        mqtt_port: int,
        transport: str = "auto",
        http_client: Optional[httpx.AsyncClient] = None,
    ):
        self.api_url = api_url.rstrip("/")
        self.mqtt_host = mqtt_host
        self.mqtt_port = mqtt_port
        self.mode = transport
        self._mqtt_client: Any = None
        self._http_client = http_client
        self._owns_http = http_client is None
        self._sem = asyncio.Semaphore(16)

    async def start(self) -> str:
        if self.mode == "auto":
            if mqtt is not None and _tcp_reachable(self.mqtt_host, self.mqtt_port):
                self.mode = "mqtt"
            else:
                self.mode = "http"

        if self.mode == "mqtt":
            if mqtt is None:
                raise RuntimeError("paho-mqtt is not installed; use --transport http")
            client = mqtt.Client(
                callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
                client_id=f"smartbox-fleetsim-{uuid.uuid4().hex[:8]}",
            )
            client.connect(self.mqtt_host, self.mqtt_port, keepalive=60)
            client.loop_start()
            self._mqtt_client = client

        if self._http_client is None:
            self._http_client = httpx.AsyncClient(base_url=self.api_url, timeout=10.0)

        return self.mode

    async def close(self) -> None:
        if self._mqtt_client is not None:
            try:
                self._mqtt_client.loop_stop()
                self._mqtt_client.disconnect()
            except Exception:
                pass
        if self._owns_http and self._http_client is not None:
            await self._http_client.aclose()

    async def provision(self, complex_id: str, count: int) -> list[str]:
        assert self._http_client is not None
        res = await self._http_client.post(
            "/api/fleet/provision",
            json={"complex_id": complex_id, "count": count},
        )
        res.raise_for_status()
        data = res.json()
        return list(data["virtual_box_ids"])

    async def publish_node(self, node: VirtualBoxNode) -> tuple[bool, bool]:
        telemetry, event = node.step()
        if self.mode == "mqtt" and self._mqtt_client is not None:
            t_topic = f"fleet/{node.complex_id}/box/{node.box_id}/telemetry"
            info_t = self._mqtt_client.publish(t_topic, json.dumps(telemetry), qos=0)
            ok_t = (info_t.rc == mqtt.MQTT_ERR_SUCCESS)
            ev_sent = False
            if event is not None:
                e_topic = f"fleet/{node.complex_id}/box/{node.box_id}/events"
                info_e = self._mqtt_client.publish(e_topic, json.dumps(event), qos=1)
                ev_sent = (info_e.rc == mqtt.MQTT_ERR_SUCCESS)
            return ok_t, ev_sent

        # HTTP ingestion path (zero-Docker Windows mode)
        assert self._http_client is not None
        async with self._sem:
            try:
                r_t = await self._http_client.post(f"/api/boxes/{node.box_id}/telemetry", json=telemetry)
                ok_t = r_t.status_code == 200
                ev_sent = False
                if event is not None:
                    r_e = await self._http_client.post(f"/api/boxes/{node.box_id}/events", json=event)
                    ev_sent = r_e.status_code == 200
                return ok_t, ev_sent
            except httpx.HTTPError as exc:
                print(f"[FleetSim] HTTP error for {node.box_id}: {exc}")
                return False, False


async def run_fleet_simulation(
    boxes: int = 50,
    complex_id: str = "colombo-heights",
    api_url: str = "http://127.0.0.1:8000",
    mqtt_host: str = "127.0.0.1",
    mqtt_port: int = 1883,
    transport: str = "auto",
    interval: float = 2.5,
    cycles: int = 0,
    http_client: Optional[httpx.AsyncClient] = None,
) -> dict[str, Any]:
    pub = FleetPublisher(
        api_url=api_url,
        mqtt_host=mqtt_host,
        mqtt_port=mqtt_port,
        transport=transport,
        http_client=http_client,
    )
    active_mode = await pub.start()
    try:
        box_ids = await pub.provision(complex_id=complex_id, count=boxes)
        nodes = [VirtualBoxNode(box_id=bid, complex_id=complex_id) for bid in box_ids]
        print(
            f"[FleetSim] Provisioned {len(nodes)} virtual boxes in '{complex_id}' "
            f"(transport={active_mode.upper()}, interval={interval}s)"
        )

        total_telemetry = 0
        total_events = 0
        cycle_idx = 0

        while cycles == 0 or cycle_idx < cycles:
            cycle_idx += 1
            t0 = time.perf_counter()
            results = await asyncio.gather(*(pub.publish_node(n) for n in nodes))
            dt = max(0.001, time.perf_counter() - t0)

            tel_ok = sum(1 for ok, _ in results if ok)
            ev_ok = sum(1 for _, ev in results if ev)
            total_telemetry += tel_ok
            total_events += ev_ok

            mismatches = sum(1 for n in nodes if n.fsm_state == "MISMATCH_HOLD")
            tampers = sum(1 for n in nodes if n.fsm_state == "TAMPER_ALERT")
            low_batt = sum(1 for n in nodes if n.battery_v < 11.4)
            rate = (tel_ok + ev_ok) / dt

            print(
                f"[FleetSim] Cycle #{cycle_idx}: {tel_ok}/{len(nodes)} telemetry, "
                f"{ev_ok} events ({rate:.1f} msg/s) | alerts: {mismatches} mismatch, "
                f"{tampers} tamper, {low_batt} low-batt"
            )

            if cycles == 0 or cycle_idx < cycles:
                await asyncio.sleep(interval)

        return {
            "transport": active_mode,
            "nodes": len(nodes),
            "cycles": cycle_idx,
            "total_telemetry": total_telemetry,
            "total_events": total_events,
        }
    finally:
        await pub.close()


def main() -> None:
    parser = argparse.ArgumentParser(description="CO3060 50-Node Virtual Apartment Fleet Simulator")
    parser.add_argument("--boxes", type=int, default=50, help="Number of virtual drop-boxes (default: 50)")
    parser.add_argument("--complex", default="colombo-heights", help="Complex ID (default: colombo-heights)")
    parser.add_argument("--api-url", default="http://127.0.0.1:8000", help="Backend API base URL")
    parser.add_argument("--mqtt-host", default="127.0.0.1", help="MQTT broker host")
    parser.add_argument("--mqtt-port", type=int, default=1883, help="MQTT broker port")
    parser.add_argument("--transport", choices=["auto", "mqtt", "http"], default="auto")
    parser.add_argument("--interval", type=float, default=2.5, help="Seconds between telemetry cycles")
    parser.add_argument("--cycles", type=int, default=0, help="Number of cycles (0 = run forever)")
    args = parser.parse_args()

    try:
        asyncio.run(
            run_fleet_simulation(
                boxes=args.boxes,
                complex_id=args.complex,
                api_url=args.api_url,
                mqtt_host=args.mqtt_host,
                mqtt_port=args.mqtt_port,
                transport=args.transport,
                interval=args.interval,
                cycles=args.cycles,
            )
        )
    except KeyboardInterrupt:
        print("\n[FleetSim] Stopped cleanly by user.")


if __name__ == "__main__":
    main()
