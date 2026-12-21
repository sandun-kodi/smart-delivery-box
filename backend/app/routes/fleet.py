import asyncio
import json
import re
import secrets
from typing import Any

from fastapi import APIRouter, Depends, HTTPException, Query, Request
from fastapi.responses import StreamingResponse
from pydantic import BaseModel, Field
from sqlalchemy import func
from sqlalchemy.orm import Session, joinedload

from app.config import DEFAULT_BOX_ID, DEFAULT_COMPLEX_ID
from app.database import SessionLocal, get_db
from app.models import Box, CodPaymentClaim, Complex, DeliveryEvent, Homeowner, Order

router = APIRouter(prefix="/api/fleet", tags=["Fleet Admin"])

LOW_BATTERY_THRESHOLD_V = 11.4


class FleetProvisionRequest(BaseModel):
    complex_id: str = Field(default=DEFAULT_COMPLEX_ID, min_length=2, max_length=64)
    count: int = Field(default=50, ge=1, le=200)
    skip_box_id: str = Field(default=DEFAULT_BOX_ID)


def _natural_box_key(box_id: str) -> str:
    return re.sub(r"\d+", lambda m: m.group(0).zfill(5), box_id)


def _serialize_fleet_box(b: Box) -> dict[str, Any]:
    ho = b.homeowner
    batt = round(float(b.battery_v or 0.0), 2)
    return {
        "box_id": b.id,
        "complex_id": b.complex_id,
        "homeowner_name": ho.full_name if ho else "Unassigned",
        "apartment_unit": ho.apartment_unit if ho else b.id,
        "status": b.status,
        "fsm_state": b.fsm_state,
        "weight_g": round(float(b.weight_g or 0.0), 1),
        "fill_pct": int(b.fill_pct or 0),
        "hatch_closed": bool(b.hatch_closed),
        "battery_v": batt,
        "low_battery": batt < LOW_BATTERY_THRESHOLD_V,
        "rssi_dbm": int(b.rssi_dbm or -60),
        "online": bool(b.online),
        "last_seen_at": b.last_seen_at.isoformat() if b.last_seen_at else None,
    }


def _build_fleet_overview(db: Session, complex_id: str, mqtt_connected: bool) -> dict[str, Any] | None:
    cpx = db.get(Complex, complex_id)
    if not cpx:
        return None

    boxes = (
        db.query(Box)
        .options(joinedload(Box.homeowner))
        .filter(Box.complex_id == complex_id)
        .all()
    )
    boxes.sort(key=lambda b: _natural_box_key(b.id))
    box_ids = [b.id for b in boxes]

    serialized_boxes = [_serialize_fleet_box(b) for b in boxes]

    total_boxes = len(serialized_boxes)
    online_boxes = sum(1 for b in serialized_boxes if b["online"])
    available_boxes = sum(1 for b in serialized_boxes if b["status"] == "AVAILABLE")
    occupied_boxes = sum(1 for b in serialized_boxes if b["status"] == "OCCUPIED")
    mismatch_boxes = sum(1 for b in serialized_boxes if b["status"] == "MISMATCH_HOLD")
    tamper_boxes = sum(1 for b in serialized_boxes if b["status"] == "TAMPER_ALERT")
    low_battery_boxes = sum(1 for b in serialized_boxes if b["low_battery"])
    avg_fill_pct = round(sum(b["fill_pct"] for b in serialized_boxes) / total_boxes, 1) if total_boxes else 0.0

    total_deliveries = 0
    total_cod_settled_lkr = 0
    settled_claims_count = 0
    pending_orders_count = 0
    alerts: list[dict[str, Any]] = []

    if box_ids:
        total_deliveries = (
            db.query(func.count(DeliveryEvent.id))
            .filter(DeliveryEvent.box_id.in_(box_ids), DeliveryEvent.event_type == "BATCH_DELIVERY")
            .scalar()
            or 0
        )
        cod_row = (
            db.query(func.coalesce(func.sum(CodPaymentClaim.cod_lkr), 0), func.count(CodPaymentClaim.id))
            .filter(CodPaymentClaim.box_id.in_(box_ids), CodPaymentClaim.status == "SETTLED_TO_COURIER")
            .first()
        )
        if cod_row:
            total_cod_settled_lkr = int(cod_row[0] or 0)
            settled_claims_count = int(cod_row[1] or 0)

        pending_orders_count = (
            db.query(func.count(Order.order_id))
            .filter(Order.box_id.in_(box_ids), Order.status == "PENDING")
            .scalar()
            or 0
        )

        recent_events = (
            db.query(DeliveryEvent)
            .filter(DeliveryEvent.box_id.in_(box_ids))
            .order_by(DeliveryEvent.id.desc())
            .limit(35)
            .all()
        )
        alerts = [
            {
                "event_uuid": e.event_uuid,
                "box_id": e.box_id,
                "type": e.event_type,
                "order_ids": e.order_ids,
                "delta_w_g": e.delta_w_g,
                "cod_lkr": e.cod_lkr,
                "detail": e.detail,
                "created_at": e.created_at.isoformat() if e.created_at else None,
            }
            for e in recent_events
        ]

    return {
        "complex": {
            "id": cpx.id,
            "name": cpx.name,
            "address": cpx.address,
        },
        "metrics": {
            "total_boxes": total_boxes,
            "online_boxes": online_boxes,
            "available_boxes": available_boxes,
            "occupied_boxes": occupied_boxes,
            "mismatch_boxes": mismatch_boxes,
            "tamper_boxes": tamper_boxes,
            "low_battery_boxes": low_battery_boxes,
            "avg_fill_pct": avg_fill_pct,
            "total_deliveries": int(total_deliveries),
            "total_cod_settled_lkr": total_cod_settled_lkr,
            "settled_claims_count": settled_claims_count,
            "pending_orders_count": int(pending_orders_count),
        },
        "boxes": serialized_boxes,
        "alerts": alerts,
        "mqtt_connected": mqtt_connected,
    }


@router.post("/provision")
def provision_virtual_fleet(body: FleetProvisionRequest, db: Session = Depends(get_db)):
    """Idempotently provision N virtual apartment drop-boxes alongside BOX-14."""
    cpx = db.get(Complex, body.complex_id)
    if not cpx:
        raise HTTPException(status_code=404, detail=f"Complex '{body.complex_id}' not found")

    created = 0
    virtual_ids: list[str] = []
    unit_letters = ("A", "B", "C", "D")
    is_default_complex = (cpx.id == DEFAULT_COMPLEX_ID)
    tenant_prefix = re.sub(r"[^A-Z0-9]", "", cpx.id.upper())[:6] or "CPX"

    idx = 1
    while len(virtual_ids) < body.count:
        box_id = f"BOX-{idx:02d}" if is_default_complex else f"{tenant_prefix}-BOX-{idx:02d}"
        idx += 1
        if box_id == body.skip_box_id:
            continue

        existing_box = db.get(Box, box_id)
        if existing_box:
            if existing_box.complex_id != cpx.id:
                continue  # Never collide with or leak another tenant's box_id
            virtual_ids.append(box_id)
            continue

        virtual_ids.append(box_id)
        floor = (len(virtual_ids) - 1) // 4 + 1
        unit_letter = unit_letters[(len(virtual_ids) - 1) % 4]
        apt_unit = f"Apt {floor}{unit_letter}"
        email = f"resident.{box_id.lower()}@{cpx.id}.smartbox.lk"

        owner = db.query(Homeowner).filter(Homeowner.email == email).first()
        if not owner:
            owner = Homeowner(
                full_name=f"Resident {apt_unit}",
                email=email,
                phone=f"+9477{1000000 + len(virtual_ids):07d}",
                apartment_unit=apt_unit,
            )
            db.add(owner)
            db.flush()

        db.add(
            Box(
                id=box_id,
                complex_id=cpx.id,
                homeowner_id=owner.id,
                hmac_secret=secrets.token_hex(16),
                status="AVAILABLE",
                fsm_state="IDLE",
                weight_g=0.0,
                fill_pct=0,
                hatch_closed=True,
                battery_v=12.5,
                rssi_dbm=-58,
                online=False,
            )
        )
        created += 1

    db.commit()
    total_boxes = db.query(func.count(Box.id)).filter(Box.complex_id == cpx.id).scalar() or 0
    return {
        "complex_id": cpx.id,
        "provisioned": created,
        "total_boxes": int(total_boxes),
        "virtual_box_ids": virtual_ids,
    }


@router.get("/overview")
def get_fleet_overview(
    request: Request,
    complex_id: str = Query(default=DEFAULT_COMPLEX_ID),
    db: Session = Depends(get_db),
):
    worker = getattr(request.app.state, "mqtt_worker", None)
    snap = _build_fleet_overview(db, complex_id, bool(worker and worker.connected))
    if snap is None:
        raise HTTPException(status_code=404, detail=f"Complex '{complex_id}' not found")
    return snap


@router.get("/stream")
async def stream_fleet_overview(
    request: Request,
    complex_id: str = Query(default=DEFAULT_COMPLEX_ID),
    once: bool = False,
):
    """Server-Sent Events (SSE) live stream for the Property Manager Fleet Dashboard."""
    with SessionLocal() as db:
        if not db.get(Complex, complex_id):
            raise HTTPException(status_code=404, detail=f"Complex '{complex_id}' not found")

    def _fetch_snapshot() -> dict[str, Any] | None:
        worker = getattr(request.app.state, "mqtt_worker", None)
        with SessionLocal() as db:
            return _build_fleet_overview(db, complex_id, bool(worker and worker.connected))

    async def event_generator():
        while True:
            if await request.is_disconnected():
                break
            snap = await asyncio.to_thread(_fetch_snapshot)
            if snap is None:
                break
            yield f"event: fleet\ndata: {json.dumps(snap)}\n\n"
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
