import os
import sys
import tempfile
from pathlib import Path

# Point tests to an isolated temporary SQLite DB and uploads dir with MQTT disabled
TMP_DIR = Path(tempfile.mkdtemp(prefix="smartbox_ep05_test_"))
os.environ["DATABASE_URL"] = f"sqlite:///{(TMP_DIR / 'test.db').as_posix()}"
os.environ["MEDIA_DIR"] = str(TMP_DIR / "uploads")
os.environ["MQTT_ENABLED"] = "false"

BACKEND_ROOT = Path(__file__).resolve().parent.parent
if str(BACKEND_ROOT) not in sys.path:
    sys.path.insert(0, str(BACKEND_ROOT))

from fastapi.testclient import TestClient  # noqa: E402
from app.main import app  # noqa: E402


def test_health_and_default_seed():
    with TestClient(app) as client:
        r = client.get("/health")
        assert r.status_code == 200
        assert r.json()["status"] == "ok"

        boxes = client.get("/api/boxes").json()["boxes"]
        assert any(b["box_id"] == "BOX-14" and b["complex_id"] == "colombo-heights" for b in boxes)

        orders = client.get("/api/orders?box_id=BOX-14").json()["orders"]
        ids = {o["order_id"]: o for o in orders}
        assert "DEX-LK-884102" in ids
        assert "DEX-LK-884199" in ids
        assert ids["DEX-LK-884199"]["is_cod"] is True
        assert ids["DEX-LK-884199"]["cod_amount_lkr"] == 12500
        assert ids["DEX-LK-884199"]["cod_escrow_status"] == "ESCROW_HELD"


def test_create_order_publishes_sync_orders_cmd():
    with TestClient(app) as client:
        payload = {
            "order_id": "DEX-LK-990555",
            "box_id": "BOX-14",
            "label": "Smart Watch (COD)",
            "preset": "small_electronics",
            "is_cod": True,
            "cod_amount_lkr": 8900,
            "otp_pin": "550123",
        }
        r = client.post("/api/orders", json=payload)
        assert r.status_code == 201
        data = r.json()
        assert data["order"]["w_min_g"] == 150.0
        assert data["order"]["w_max_g"] == 400.0
        assert data["order"]["cod_escrow_status"] == "ESCROW_HELD"
        assert data["mqtt_cmd"]["topic"] == "fleet/colombo-heights/box/BOX-14/cmd"
        assert data["mqtt_cmd"]["envelope"]["action"] == "SYNC_ORDERS"


def test_qos1_event_uuid_deduplication_and_state_updates():
    with TestClient(app) as client:
        ev = {
            "event_uuid": "11111111-2222-4333-8444-555555555555",
            "seq": 7,
            "type": "BATCH_DELIVERY",
            "order_ids": "DEX-LK-884102,DEX-LK-884199",
            "delta_w_g": 1310,
            "cod_lkr": 12500,
            "detail": "Weight verified + PoD JPEG captured",
        }
        r1 = client.post("/api/boxes/BOX-14/events", json=ev)
        assert r1.status_code == 200
        assert r1.json() == {"inserted": True, "status": "inserted"}

        # Re-deliver exact same QoS 1 event_uuid -> must deduplicate cleanly!
        r2 = client.post("/api/boxes/BOX-14/events", json=ev)
        assert r2.status_code == 200
        assert r2.json() == {"inserted": False, "status": "duplicate_ignored"}

        events = client.get("/api/boxes/BOX-14/events").json()["events"]
        matching = [e for e in events if e["event_uuid"] == ev["event_uuid"]]
        assert len(matching) == 1

        # Verify box transitioned to OCCUPIED and orders marked CONSUMED
        box = client.get("/api/boxes/BOX-14").json()
        assert box["status"] == "OCCUPIED"
        orders = {o["order_id"]: o for o in client.get("/api/orders?box_id=BOX-14").json()["orders"]}
        assert orders["DEX-LK-884102"]["status"] == "CONSUMED"
        assert orders["DEX-LK-884199"]["status"] == "CONSUMED"


def test_telemetry_ingestion():
    with TestClient(app) as client:
        r = client.post(
            "/api/boxes/BOX-14/telemetry",
            json={
                "seq": 12,
                "state": "IDLE",
                "weight_g": 1310.0,
                "fill_pct": 65,
                "hatch_closed": True,
                "batt_v": 12.1,
                "rssi": -61,
            },
        )
        assert r.status_code == 200
        box = client.get("/api/boxes/BOX-14").json()
        assert box["fill_pct"] == 65
        assert box["battery_v"] == 12.1
        assert box["online"] is True


def test_presigned_jpeg_upload_and_validation():
    with TestClient(app) as client:
        pre = client.post("/api/media/presign", json={"box_id": "BOX-14", "order_id": "DEX-LK-884199"})
        assert pre.status_code == 200
        key = pre.json()["photo_key"]

        # Non-JPEG payload must be rejected with 415
        bad = client.put(f"/api/media/upload/{key}", content=b"not-a-jpeg")
        assert bad.status_code == 415

        # Valid 4 KB JFIF JPEG (matching hal_camera.cpp stub) must succeed
        valid_jpg = b"\xff\xd8\xff\xe0\x00\x10JFIF" + (b"\x55" * 4084) + b"\xff\xd9"
        up = client.put(f"/api/media/upload/{key}", content=valid_jpg)
        assert up.status_code == 200
        assert up.json()["bytes_saved"] == len(valid_jpg)

        fetched = client.get(f"/api/media/{key}")
        assert fetched.status_code == 200
        assert fetched.headers["content-type"] == "image/jpeg"
        assert fetched.content == valid_jpg


def test_qa_regressions_whitespace_and_tenant_isolation():
    from app.database import SessionLocal
    from app.models import Box, Order
    from app.mqtt_worker import ingest_event_payload, ingest_telemetry_payload

    with TestClient(app) as client:
        # 1. Whitespace-padded duplicate order_id returns 409 (never 500)
        dup = client.post(
            "/api/orders",
            json={"order_id": " DEX-LK-884102 ", "box_id": "BOX-14", "label": "Dup", "preset": "apparel"},
        )
        assert dup.status_code == 409

        # 2. Blank whitespace-only order_id/label returns 422
        blank = client.post(
            "/api/orders",
            json={"order_id": "   ", "box_id": "BOX-14", "label": "   ", "preset": "apparel"},
        )
        assert blank.status_code == 422

        # 3. Negative query limit returns 422
        assert client.get("/api/boxes/BOX-14/events?limit=-5").status_code == 422

    # 4. Wrong complex_id rejected; cross-box event cannot mutate another box's order
    db = SessionLocal()
    try:
        assert ingest_telemetry_payload(db, "wrong-complex", "BOX-14", {"weight_g": 999.0}) is False
        ok, status = ingest_event_payload(db, "wrong-complex", "BOX-14", {"type": "TAMPER_ALERT"})
        assert ok is False and status == "unknown_or_wrong_complex"

        if not db.get(Box, "BOX-99"):
            db.add(Box(id="BOX-99", complex_id="colombo-heights", hmac_secret="test-secret-99"))
            db.commit()
        if not db.get(Order, "DEX-LK-BOX14-ONLY"):
            db.add(Order(order_id="DEX-LK-BOX14-ONLY", box_id="BOX-14", label="Protected", w_min_g=100, w_max_g=200))
            db.commit()

        ingest_event_payload(
            db,
            "colombo-heights",
            "BOX-99",
            {"event_uuid": "99999999-1111-4222-8333-444444444444", "type": "BATCH_DELIVERY", "order_ids": "DEX-LK-BOX14-ONLY"},
        )
        assert db.get(Order, "DEX-LK-BOX14-ONLY").status == "PENDING"
    finally:
        db.close()
