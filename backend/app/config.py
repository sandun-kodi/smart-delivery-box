import os
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent.parent

# Defaults to local SQLite for zero-Docker development; Docker Compose injects PostgreSQL 16 URL
DATABASE_URL = os.getenv("DATABASE_URL", f"sqlite:///{(BASE_DIR / 'smartbox.db').as_posix()}")

MQTT_HOST = os.getenv("MQTT_HOST", "localhost")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_ENABLED = os.getenv("MQTT_ENABLED", "true").lower() in ("1", "true", "yes")

MEDIA_DIR = Path(os.getenv("MEDIA_DIR", str(BASE_DIR / "uploads")))
MEDIA_DIR.mkdir(parents=True, exist_ok=True)

# Provisioned device HMAC secrets (matching firmware/src/qr_payment.cpp)
DEFAULT_BOX_SECRET = os.getenv("BOX14_HMAC_SECRET", "CO3060-BOX14-DEV-SECRET-2026")
DEFAULT_COMPLEX_ID = os.getenv("DEFAULT_COMPLEX_ID", "colombo-heights")
DEFAULT_BOX_ID = os.getenv("DEFAULT_BOX_ID", "BOX-14")
