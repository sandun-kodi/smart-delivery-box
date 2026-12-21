from sqlalchemy import create_engine, event
from sqlalchemy.orm import sessionmaker, Session

from app.config import (
    DATABASE_URL,
    DEFAULT_BOX_ID,
    DEFAULT_BOX_SECRET,
    DEFAULT_COMPLEX_ID,
)
from app.models import Base, Box, Complex, Homeowner, Order

connect_args = {"check_same_thread": False, "timeout": 15} if DATABASE_URL.startswith("sqlite") else {}
engine = create_engine(DATABASE_URL, connect_args=connect_args, pool_pre_ping=True)

if DATABASE_URL.startswith("sqlite"):
    @event.listens_for(engine, "connect")
    def _set_sqlite_pragmas(dbapi_connection, _connection_record):
        cursor = dbapi_connection.cursor()
        try:
            cursor.execute("PRAGMA journal_mode=WAL;")
            cursor.execute("PRAGMA synchronous=NORMAL;")
            cursor.execute("PRAGMA busy_timeout=5000;")
        finally:
            cursor.close()

SessionLocal = sessionmaker(autocommit=False, autoflush=False, bind=engine)


def get_db():
    db = SessionLocal()
    try:
        yield db
    finally:
        db.close()


def seed_default_data(db: Session) -> None:
    """Seed Colombo Heights Apartment Complex, Kasun, Box #14, and 2 demo Daraz orders."""
    cpx = db.get(Complex, DEFAULT_COMPLEX_ID)
    if not cpx:
        cpx = Complex(
            id=DEFAULT_COMPLEX_ID,
            name="Colombo Heights Residences",
            address="Colombo 03, Sri Lanka",
        )
        db.add(cpx)
        db.flush()

    owner = db.query(Homeowner).filter(Homeowner.email == "kasun@eng.pdn.ac.lk").first()
    if not owner:
        owner = Homeowner(
            full_name="Kasun Perera",
            email="kasun@eng.pdn.ac.lk",
            phone="+94771234567",
            apartment_unit="Apt 4B",
        )
        db.add(owner)
        db.flush()

    box = db.get(Box, DEFAULT_BOX_ID)
    if not box:
        box = Box(
            id=DEFAULT_BOX_ID,
            complex_id=cpx.id,
            homeowner_id=owner.id,
            hmac_secret=DEFAULT_BOX_SECRET,
            status="AVAILABLE",
            fsm_state="IDLE",
        )
        db.add(box)
        db.flush()

    if not db.get(Order, "DEX-LK-884102"):
        db.add(
            Order(
                order_id="DEX-LK-884102",
                box_id=box.id,
                label="USB-C Hub (Prepaid)",
                w_min_g=150.0,
                w_max_g=400.0,
                is_cod=False,
                cod_amount_lkr=0,
                cod_escrow_status="NONE",
                otp_pin="441102",
                status="PENDING",
            )
        )

    if not db.get(Order, "DEX-LK-884199"):
        db.add(
            Order(
                order_id="DEX-LK-884199",
                box_id=box.id,
                label="Wireless Mechanical Keyboard (COD)",
                w_min_g=900.0,
                w_max_g=1350.0,
                is_cod=True,
                cod_amount_lkr=12500,
                cod_escrow_status="ESCROW_HELD",
                otp_pin="441199",
                status="PENDING",
            )
        )

    db.commit()


def init_db() -> None:
    Base.metadata.create_all(bind=engine)
    db = SessionLocal()
    try:
        seed_default_data(db)
    finally:
        db.close()
