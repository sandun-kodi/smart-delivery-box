import os
import sys
import tempfile
from pathlib import Path

TMP_DIR = Path(tempfile.mkdtemp(prefix="smartbox_ep06_test_"))
os.environ["DATABASE_URL"] = f"sqlite:///{(TMP_DIR / 'test_ep06.db').as_posix()}"
os.environ["MEDIA_DIR"] = str(TMP_DIR / "uploads")
os.environ["MQTT_ENABLED"] = "false"

BACKEND_ROOT = Path(__file__).resolve().parent.parent
if str(BACKEND_ROOT) not in sys.path:
    sys.path.insert(0, str(BACKEND_ROOT))

from fastapi.testclient import TestClient  # noqa: E402
from app.config import DEFAULT_BOX_SECRET  # noqa: E402
from app.crypto_verify import compute_cod_hmac_hex16, verify_cod_signature  # noqa: E402
from app.main import app  # noqa: E402


def _make_signed_params(
    b="BOX-14",
    o="DEX-LK-884199",
    a=12500,
    w=1310,
    t=1734800000,
    n="a1b2c3d4",
    secret=DEFAULT_BOX_SECRET,
):
    sig = compute_cod_hmac_hex16(secret, b, o, a, w, t, n)
    return {"b": b, "o": o, "a": a, "w": w, "t": t, "n": n, "s": sig}


def test_hmac_parity_and_tamper_rejection():
    p = _make_signed_params()
    assert verify_cod_signature(DEFAULT_BOX_SECRET, p["b"], p["o"], p["a"], p["w"], p["t"], p["n"], p["s"]) is True
    # Tampering amount by 1 LKR must fail verification
    assert verify_cod_signature(DEFAULT_BOX_SECRET, p["b"], p["o"], p["a"] + 1, p["w"], p["t"], p["n"], p["s"]) is False


def test_forged_qr_rejected_403():
    with TestClient(app) as client:
        bad = _make_signed_params(n="deadbeef")
        bad["a"] = 99999  # Tampered amount!
        r_get = client.get("/pay/claim", params=bad)
        assert r_get.status_code == 403
        assert "Invalid Payment QR" in r_get.text

        r_post = client.post("/pay/claim/settle", json=bad)
        assert r_post.status_code == 403


def test_valid_qr_claim_settlement_and_replay_protection():
    with TestClient(app) as client:
        params = _make_signed_params(n="c0ffee01")

        # 1. Courier scans QR -> GET /pay/claim renders verified mobile page
        r_page = client.get("/pay/claim", params=params)
        assert r_page.status_code == 200
        assert "12,500.00 LKR" in r_page.text
        assert "DEX-LK-884199" in r_page.text
        assert "HMAC-SHA256 OK" in r_page.text

        # 2. Courier taps Claim -> POST /pay/claim/settle settles escrow + sends MQTT COD_PAID
        r_settle = client.post("/pay/claim/settle", json=params)
        assert r_settle.status_code == 200
        data = r_settle.json()
        assert data["status"] == "SETTLED_TO_COURIER"
        assert data["settlement_ref"].startswith("LQR-")
        assert data["mqtt_cmd"]["topic"] == "fleet/colombo-heights/box/BOX-14/cmd"
        assert data["mqtt_cmd"]["envelope"]["action"] == "COD_PAID"

        # 3. Order escrow status updated to SETTLED_TO_COURIER
        orders = {o["order_id"]: o for o in client.get("/api/orders?box_id=BOX-14").json()["orders"]}
        assert orders["DEX-LK-884199"]["cod_escrow_status"] == "SETTLED_TO_COURIER"
        assert orders["DEX-LK-884199"]["status"] == "CONSUMED"

        # 4. Re-posting the same nonce is blocked with 409 (Replay Protected!)
        r_replay = client.post("/pay/claim/settle", json=params)
        assert r_replay.status_code == 409
        assert "Replay Protected" in r_replay.json()["detail"]

        # 5. Re-scanning GET /pay/claim shows Already Settled receipt
        r_rescan = client.get("/pay/claim", params=params)
        assert r_rescan.status_code == 200
        assert "Already Settled (Replay Protected)" in r_rescan.text


def test_lan_info_endpoint():
    with TestClient(app) as client:
        r = client.get("/api/pay/lan-info")
        assert r.status_code == 200
        data = r.json()
        assert "qr_host" in data
        assert "/pay/claim" in data["example_claim_base"]


def test_qa_regressions_uppercase_nonce_js_escape_and_cross_box_isolation():
    import json
    import re
    from app.database import SessionLocal
    from app.models import Box, Order

    with TestClient(app) as client:
        # 1. Uppercase hex nonce + special chars in order ref preserve exact payload in <script>
        params = _make_signed_params(o="DEX&LK'884", n="A1B2C3D4")
        r_page = client.get("/pay/claim", params=params)
        assert r_page.status_code == 200
        m = re.search(r"const claimPayload = (\{.*?\});", r_page.text)
        assert m is not None
        embedded = json.loads(m.group(1))
        assert embedded["n"] == "A1B2C3D4"
        assert embedded["o"] == "DEX&LK'884"

        r_settle = client.post("/pay/claim/settle", json=embedded)
        assert r_settle.status_code == 200
        # Replay with lowercased version of the same nonce must still be blocked (409)
        lower_params = _make_signed_params(o="DEX&LK'884", n="a1b2c3d4")
        assert client.post("/pay/claim/settle", json=lower_params).status_code == 409

        # 2. Cross-box isolation: BOX-98 cannot settle BOX-14's order
        db = SessionLocal()
        try:
            if not db.get(Box, "BOX-98"):
                db.add(Box(id="BOX-98", complex_id="colombo-heights", hmac_secret="BOX98-SECRET-KEY"))
            if not db.get(Order, "DEX-LK-ISO-14"):
                db.add(Order(order_id="DEX-LK-ISO-14", box_id="BOX-14", label="ISO", w_min_g=100, w_max_g=200, is_cod=True, cod_amount_lkr=5000, cod_escrow_status="ESCROW_HELD"))
            db.commit()
        finally:
            db.close()

        box98_params = _make_signed_params(b="BOX-98", o="DEX-LK-ISO-14", a=5000, n="feed9801", secret="BOX98-SECRET-KEY")
        assert client.post("/pay/claim/settle", json=box98_params).status_code == 200

        db = SessionLocal()
        try:
            assert db.get(Order, "DEX-LK-ISO-14").cod_escrow_status == "ESCROW_HELD"
        finally:
            db.close()
