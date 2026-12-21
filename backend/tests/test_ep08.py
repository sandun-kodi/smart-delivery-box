import hashlib
import json
import uuid
import pytest
from fastapi.testclient import TestClient

from app.database import SessionLocal
from app.main import app
from app.models import Box, CodPaymentClaim, Homeowner


@pytest.fixture(scope="module")
def client():
    with TestClient(app) as c:
        yield c


def _ensure_test_box(box_id: str = "BOX-97") -> None:
    with SessionLocal() as db:
        if not db.get(Box, box_id):
            ho = db.query(Homeowner).filter(Homeowner.email == "kasun@eng.pdn.ac.lk").first()
            db.add(
                Box(
                    id=box_id,
                    complex_id="colombo-heights",
                    homeowner_id=ho.id if ho else None,
                    hmac_secret="CO3060-BOX97-TEST-SECRET",
                    status="AVAILABLE",
                )
            )
            db.commit()


def test_homeowner_pwa_root_and_static_assets(client: TestClient):
    r_root = client.get("/")
    assert r_root.status_code == 200
    assert "text/html" in r_root.headers["content-type"]
    assert "Smart Drop-Box" in r_root.text
    assert "mismatchBanner" in r_root.text
    assert "pinUpdateForm" in r_root.text

    r_manifest = client.get("/manifest.json")
    assert r_manifest.status_code == 200
    m = r_manifest.json()
    assert m["display"] == "standalone"
    assert m["start_url"] == "/"

    assert client.get("/static/styles.css").status_code == 200
    assert client.get("/static/app.js").status_code == 200


def test_pin_rotation_salted_sha256_parity_and_validation(client: TestClient):
    # Invalid PINs rejected with 422
    assert client.post("/api/boxes/BOX-14/pin", json={"pin": "123"}).status_code == 422
    assert client.post("/api/boxes/BOX-14/pin", json={"pin": "12ab56"}).status_code == 422
    assert client.post("/api/boxes/BOX-14/pin", json={"pin": "123456789"}).status_code == 422

    # Valid 6-digit PIN rotates hash and pushes MQTT SET_PIN_HASH
    test_pin = "987654"
    r = client.post("/api/boxes/BOX-14/pin", json={"pin": test_pin})
    assert r.status_code == 200
    body = r.json()
    assert "pin" not in body  # Plaintext PIN must never be echoed back

    salt_hex = body["salt_hex"]
    hash_hex = body["hash_hex"]
    assert len(salt_hex) == 32
    assert len(hash_hex) == 64

    # Exact parity check with firmware/src/security_auth.cpp: SHA256(f"{salt_hex}:{pin}")
    expected_hash = hashlib.sha256(f"{salt_hex}:{test_pin}".encode("utf-8")).hexdigest()
    assert hash_hex == expected_hash

    mqtt_cmd = body["mqtt_cmd"]
    assert mqtt_cmd["topic"] == "fleet/colombo-heights/box/BOX-14/cmd"
    assert mqtt_cmd["envelope"]["action"] == "SET_PIN_HASH"
    assert mqtt_cmd["envelope"]["payload"] == {"salt_hex": salt_hex, "hash_hex": hash_hex}


def test_dashboard_claims_and_sse_stream(client: TestClient):
    _ensure_test_box("BOX-97")

    # Seed a settled COD receipt for BOX-97
    nonce = uuid.uuid4().hex[:16]
    ref = f"LQR-TEST-{nonce[:6].upper()}"
    with SessionLocal() as db:
        db.add(
            CodPaymentClaim(
                nonce=nonce,
                box_id="BOX-97",
                batch_ref="DEX-LK-884199",
                cod_lkr=12500,
                delta_w_g=1150,
                hmac_hex="a" * 64,
                settlement_ref=ref,
                status="SETTLED_TO_COURIER",
            )
        )
        db.commit()

    r_claims = client.get("/api/boxes/BOX-97/claims")
    assert r_claims.status_code == 200
    claims = r_claims.json()["claims"]
    assert any(c["settlement_ref"] == ref and c["cod_lkr"] == 12500 for c in claims)

    r_dash = client.get("/api/boxes/BOX-97/dashboard")
    assert r_dash.status_code == 200
    snap = r_dash.json()
    assert snap["box"]["box_id"] == "BOX-97"
    assert "homeowner_name" in snap["box"]
    assert "small_electronics" in snap["presets"]
    assert any(c["settlement_ref"] == ref for c in snap["claims"])

    # SSE stream single-frame check
    r_sse = client.get("/api/boxes/BOX-97/stream?once=true")
    assert r_sse.status_code == 200
    assert "text/event-stream" in r_sse.headers["content-type"]
    assert "event: snapshot" in r_sse.text
    data_line = next(line for line in r_sse.text.splitlines() if line.startswith("data: "))
    parsed = json.loads(data_line[len("data: "):])
    assert parsed["box"]["box_id"] == "BOX-97"


def test_mismatch_hold_and_remote_cod_override(client: TestClient):
    _ensure_test_box("BOX-97")

    ev_uuid = str(uuid.uuid4())
    r_ev = client.post(
        "/api/boxes/BOX-97/events",
        json={
            "event_uuid": ev_uuid,
            "seq": 99,
            "type": "WEIGHT_MISMATCH",
            "order_ids": "DEX-LK-884199",
            "delta_w_g": 2100,
            "cod_lkr": 12500,
            "detail": "Expected 900-1350g, got 2100g",
        },
    )
    assert r_ev.status_code == 200
    assert r_ev.json()["inserted"] is True

    dash = client.get("/api/boxes/BOX-97/dashboard").json()
    assert dash["box"]["status"] == "MISMATCH_HOLD"

    r_cmd = client.post(
        "/api/boxes/BOX-97/cmd",
        json={"action": "REMOTE_COD_OVERRIDE", "payload": {"approved_by": "homeowner"}},
    )
    assert r_cmd.status_code == 200
    assert r_cmd.json()["envelope"]["action"] == "REMOTE_COD_OVERRIDE"
