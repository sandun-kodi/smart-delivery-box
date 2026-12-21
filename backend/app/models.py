from datetime import datetime, timezone
from sqlalchemy import (
    Boolean,
    Column,
    DateTime,
    Float,
    ForeignKey,
    Integer,
    String,
    Text,
)
from sqlalchemy.orm import DeclarativeBase, relationship


def utcnow() -> datetime:
    return datetime.now(timezone.utc)


class Base(DeclarativeBase):
    pass


class Complex(Base):
    __tablename__ = "complexes"

    id = Column(String(64), primary_key=True)  # e.g. "colombo-heights"
    name = Column(String(120), nullable=False)
    address = Column(String(255), default="Colombo, Sri Lanka")
    created_at = Column(DateTime(timezone=True), default=utcnow)

    boxes = relationship("Box", back_populates="complex", cascade="all, delete-orphan")


class Homeowner(Base):
    __tablename__ = "homeowners"

    id = Column(Integer, primary_key=True, autoincrement=True)
    full_name = Column(String(120), nullable=False)
    email = Column(String(160), unique=True, nullable=False)
    phone = Column(String(32), default="+94771234567")
    apartment_unit = Column(String(32), default="Apt 4B")
    pin_salt_hex = Column(String(64), default="")
    pin_hash_hex = Column(String(128), default="")
    created_at = Column(DateTime(timezone=True), default=utcnow)

    boxes = relationship("Box", back_populates="homeowner")


class Box(Base):
    __tablename__ = "boxes"

    id = Column(String(32), primary_key=True)  # e.g. "BOX-14"
    complex_id = Column(String(64), ForeignKey("complexes.id"), nullable=False, index=True)
    homeowner_id = Column(Integer, ForeignKey("homeowners.id"), nullable=True)
    hmac_secret = Column(String(128), nullable=False)
    status = Column(String(32), default="AVAILABLE")  # AVAILABLE, OCCUPIED, MISMATCH_HOLD, TAMPER_ALERT
    fsm_state = Column(String(32), default="IDLE")
    weight_g = Column(Float, default=0.0)
    fill_pct = Column(Integer, default=0)
    hatch_closed = Column(Boolean, default=True)
    battery_v = Column(Float, default=12.4)
    rssi_dbm = Column(Integer, default=-55)
    online = Column(Boolean, default=False)
    last_seen_at = Column(DateTime(timezone=True), default=utcnow)

    complex = relationship("Complex", back_populates="boxes")
    homeowner = relationship("Homeowner", back_populates="boxes")
    orders = relationship("Order", back_populates="box", cascade="all, delete-orphan")
    events = relationship("DeliveryEvent", back_populates="box", cascade="all, delete-orphan")


class Order(Base):
    __tablename__ = "orders"

    order_id = Column(String(64), primary_key=True)  # e.g. "DEX-LK-884199"
    box_id = Column(String(32), ForeignKey("boxes.id"), nullable=False, index=True)
    label = Column(String(120), nullable=False)
    w_min_g = Column(Float, nullable=False)
    w_max_g = Column(Float, nullable=False)
    is_cod = Column(Boolean, default=False)
    cod_amount_lkr = Column(Integer, default=0)
    cod_escrow_status = Column(String(32), default="NONE")  # NONE, ESCROW_HELD, SETTLED_TO_COURIER, REFUNDED
    otp_pin = Column(String(12), default="")
    status = Column(String(32), default="PENDING")  # PENDING, CONSUMED, MISMATCH_HOLD, DISPUTED
    created_at = Column(DateTime(timezone=True), default=utcnow)
    updated_at = Column(DateTime(timezone=True), default=utcnow, onupdate=utcnow)

    box = relationship("Box", back_populates="orders")


class DeliveryEvent(Base):
    __tablename__ = "delivery_events"

    id = Column(Integer, primary_key=True, autoincrement=True)
    event_uuid = Column(String(64), unique=True, nullable=False, index=True)  # QoS 1 deduplication key!
    box_id = Column(String(32), ForeignKey("boxes.id"), nullable=False, index=True)
    seq = Column(Integer, default=0)
    event_type = Column(String(48), nullable=False)  # BATCH_DELIVERY, COD_QR_ISSUED, WEIGHT_MISMATCH, etc.
    order_ids = Column(String(255), default="")
    delta_w_g = Column(Integer, default=0)
    cod_lkr = Column(Integer, default=0)
    qr_nonce = Column(String(32), default="")
    photo_key = Column(String(160), default="")
    detail = Column(Text, default="")
    created_at = Column(DateTime(timezone=True), default=utcnow)

    box = relationship("Box", back_populates="events")


class CodPaymentClaim(Base):
    __tablename__ = "cod_payment_claims"

    id = Column(Integer, primary_key=True, autoincrement=True)
    nonce = Column(String(32), unique=True, nullable=False, index=True)  # Blocks QR screenshot replay!
    box_id = Column(String(32), ForeignKey("boxes.id"), nullable=False, index=True)
    batch_ref = Column(String(64), nullable=False)
    cod_lkr = Column(Integer, nullable=False)
    delta_w_g = Column(Integer, default=0)
    hmac_hex = Column(String(64), nullable=False)
    settlement_ref = Column(String(64), unique=True, nullable=False)
    status = Column(String(32), default="SETTLED_TO_COURIER")
    claimed_at = Column(DateTime(timezone=True), default=utcnow)


class TelemetryLog(Base):
    __tablename__ = "telemetry_logs"

    id = Column(Integer, primary_key=True, autoincrement=True)
    box_id = Column(String(32), ForeignKey("boxes.id"), nullable=False, index=True)
    seq = Column(Integer, default=0)
    fsm_state = Column(String(32), default="IDLE")
    weight_g = Column(Float, default=0.0)
    fill_pct = Column(Integer, default=0)
    hatch_closed = Column(Boolean, default=True)
    battery_v = Column(Float, default=12.4)
    rssi_dbm = Column(Integer, default=-55)
    recorded_at = Column(DateTime(timezone=True), default=utcnow)
