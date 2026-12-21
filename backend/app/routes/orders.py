from typing import Optional
from fastapi import APIRouter, Depends, HTTPException, Request
from pydantic import BaseModel, Field
from sqlalchemy.orm import Session

from app.database import get_db
from app.models import Box, Order

router = APIRouter(prefix="/api/orders", tags=["Orders"])

# Category presets with automatic packaging tolerance buffers (+/-20% or +/-150g)
WEIGHT_PRESETS = {
    "small_electronics": (150.0, 400.0),
    "apparel": (200.0, 600.0),
    "keyboard_peripherals": (900.0, 1350.0),
    "books_stationery": (300.0, 1200.0),
    "heavy_parcel": (1500.0, 4500.0),
}


class OrderCreate(BaseModel):
    order_id: str = Field(..., min_length=3, max_length=64, examples=["DEX-LK-990123"])
    box_id: str = Field(default="BOX-14")
    label: str = Field(..., min_length=1, max_length=120, examples=["Bluetooth Earbuds"])
    preset: Optional[str] = Field(default=None, examples=["small_electronics"])
    w_min_g: Optional[float] = Field(default=None, ge=10.0, le=10000.0)
    w_max_g: Optional[float] = Field(default=None, ge=10.0, le=10000.0)
    is_cod: bool = False
    cod_amount_lkr: int = Field(default=0, ge=0)
    otp_pin: str = Field(default="", max_length=12)


def _serialize_order(o: Order) -> dict:
    return {
        "order_id": o.order_id,
        "box_id": o.box_id,
        "label": o.label,
        "w_min_g": o.w_min_g,
        "w_max_g": o.w_max_g,
        "is_cod": o.is_cod,
        "cod_amount_lkr": o.cod_amount_lkr,
        "cod_escrow_status": o.cod_escrow_status,
        "otp_pin": o.otp_pin,
        "status": o.status,
    }


@router.get("")
def list_orders(box_id: Optional[str] = None, db: Session = Depends(get_db)):
    q = db.query(Order)
    if box_id:
        q = q.filter(Order.box_id == box_id)
    orders = q.order_by(Order.created_at.desc()).all()
    return {"orders": [_serialize_order(o) for o in orders], "presets": WEIGHT_PRESETS}


@router.post("", status_code=201)
def create_order(body: OrderCreate, request: Request, db: Session = Depends(get_db)):
    order_id = body.order_id.strip()
    label = body.label.strip()
    if len(order_id) < 3 or len(label) < 1:
        raise HTTPException(status_code=422, detail="order_id (>=3 chars) and label cannot be blank")

    box = db.get(Box, body.box_id.strip())
    if not box:
        raise HTTPException(status_code=404, detail=f"Box '{body.box_id}' not found")

    if db.get(Order, order_id):
        raise HTTPException(status_code=409, detail=f"Order '{order_id}' already exists")

    # Resolve weight bounds from preset or manual entry
    if body.preset and body.preset in WEIGHT_PRESETS:
        w_min, w_max = WEIGHT_PRESETS[body.preset]
    elif body.w_min_g is not None and body.w_max_g is not None:
        w_min, w_max = body.w_min_g, body.w_max_g
    else:
        raise HTTPException(
            status_code=422,
            detail="Provide either a valid 'preset' or both 'w_min_g' and 'w_max_g'",
        )

    if w_min >= w_max:
        raise HTTPException(status_code=422, detail="w_min_g must be strictly less than w_max_g")

    if body.is_cod and body.cod_amount_lkr <= 0:
        raise HTTPException(status_code=422, detail="COD orders must have cod_amount_lkr > 0")

    order = Order(
        order_id=order_id,
        box_id=box.id,
        label=label,
        w_min_g=w_min,
        w_max_g=w_max,
        is_cod=body.is_cod,
        cod_amount_lkr=body.cod_amount_lkr if body.is_cod else 0,
        cod_escrow_status="ESCROW_HELD" if body.is_cod else "NONE",
        otp_pin=body.otp_pin.strip(),
        status="PENDING",
    )
    db.add(order)
    db.commit()
    db.refresh(order)

    # Publish SYNC_ORDERS command over MQTT to the target box
    mqtt_worker = request.app.state.mqtt_worker
    cmd_record = mqtt_worker.publish_box_command(
        complex_id=box.complex_id,
        box_id=box.id,
        action="SYNC_ORDERS",
        payload={"order": _serialize_order(order)},
    )

    return {"order": _serialize_order(order), "mqtt_cmd": cmd_record}


@router.delete("/{order_id}")
def delete_order(order_id: str, db: Session = Depends(get_db)):
    order = db.get(Order, order_id)
    if not order:
        raise HTTPException(status_code=404, detail="Order not found")
    db.delete(order)
    db.commit()
    return {"deleted": order_id}
