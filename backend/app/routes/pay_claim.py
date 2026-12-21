import html
import json
import re
import uuid
from fastapi import APIRouter, Depends, HTTPException, Query, Request
from fastapi.responses import HTMLResponse
from pydantic import BaseModel, Field
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session

from app.crypto_verify import detect_lan_ipv4, verify_cod_signature
from app.database import get_db
from app.models import Box, CodPaymentClaim, DeliveryEvent, Order, utcnow

router = APIRouter(tags=["COD QR Payment Settlement"])

HEX_NONCE_RE = re.compile(r"^[0-9a-fA-F]{6,32}$")
HEX_SIG_RE = re.compile(r"^[0-9a-fA-F]{16}$")


class SettleRequest(BaseModel):
    b: str = Field(..., min_length=2, max_length=32)
    o: str = Field(..., min_length=2, max_length=64)
    a: int = Field(..., gt=0, le=10_000_000)
    w: int = Field(..., ge=-5000, le=50000)
    t: int = Field(..., ge=0)
    n: str = Field(..., min_length=6, max_length=32)
    s: str = Field(..., min_length=16, max_length=16)


def _render_mobile_page(title: str, badge: str, badge_bg: str, body_html: str) -> str:
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>{html.escape(title)} — Smart Parcel Drop-Box</title>
<style>
  * {{ box-sizing: border-box; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }}
  body {{ margin: 0; padding: 18px; background: #0f172a; color: #0f172a; display: flex; justify-content: center; align-items: flex-start; min-height: 100vh; }}
  .card {{ width: 100%; max-width: 420px; background: #ffffff; border-radius: 16px; overflow: hidden; box-shadow: 0 20px 50px rgba(0,0,0,0.35); }}
  .hdr {{ background: {badge_bg}; color: #ffffff; padding: 20px; text-align: center; }}
  .hdr h1 {{ margin: 0 0 6px 0; font-size: 20px; }}
  .hdr .pill {{ display: inline-block; background: rgba(255,255,255,0.2); padding: 4px 12px; border-radius: 999px; font-size: 12px; font-weight: 600; letter-spacing: 0.4px; }}
  .content {{ padding: 20px; }}
  .amount {{ font-size: 32px; font-weight: 800; text-align: center; color: #0f172a; margin: 4px 0 16px 0; }}
  .row {{ display: flex; justify-content: space-between; padding: 9px 0; border-bottom: 1px solid #e2e8f0; font-size: 14px; }}
  .row .k {{ color: #64748b; }}
  .row .v {{ font-weight: 600; color: #0f172a; text-align: right; }}
  .btn {{ display: block; width: 100%; margin-top: 18px; padding: 14px; border: none; border-radius: 10px; background: #16a34a; color: #ffffff; font-size: 16px; font-weight: 700; cursor: pointer; }}
  .btn:hover {{ background: #15803d; }}
  .btn:disabled {{ background: #94a3b8; cursor: not-allowed; }}
  .note {{ margin-top: 14px; font-size: 12px; color: #64748b; text-align: center; line-height: 1.45; }}
  .seal {{ margin-top: 12px; padding: 10px; background: #f0fdf4; border: 1px solid #bbf7d0; border-radius: 8px; font-size: 12px; color: #166534; text-align: center; font-weight: 600; }}
  .warn {{ margin-top: 12px; padding: 10px; background: #fef3c7; border: 1px solid #fde68a; border-radius: 8px; font-size: 13px; color: #92400e; text-align: center; font-weight: 600; }}
</style>
</head>
<body>
  <div class="card">
    <div class="hdr">
      <div class="pill">{html.escape(badge)}</div>
      <h1>{html.escape(title)}</h1>
    </div>
    <div class="content">
      {body_html}
    </div>
  </div>
</body>
</html>"""


@router.get("/api/pay/lan-info")
def get_lan_info(request: Request):
    """Returns the LAN IPv4 + port so Wokwi / ESP32-S3 QR URLs open directly on a smartphone."""
    lan_ip = detect_lan_ipv4()
    port = request.url.port or 8000
    return {
        "lan_ip": lan_ip,
        "port": port,
        "qr_host": f"{lan_ip}:{port}",
        "example_claim_base": f"http://{lan_ip}:{port}/pay/claim",
    }


@router.get("/pay/claim", response_class=HTMLResponse)
def get_pay_claim_page(
    b: str = Query(..., min_length=2, max_length=32),
    o: str = Query(..., min_length=2, max_length=64),
    a: int = Query(..., gt=0, le=10_000_000),
    w: int = Query(..., ge=-5000, le=50000),
    t: int = Query(..., ge=0),
    n: str = Query(..., min_length=6, max_length=32),
    s: str = Query(..., min_length=16, max_length=16),
    db: Session = Depends(get_db),
):
    box = db.get(Box, b)
    if not box or not HEX_NONCE_RE.match(n) or not HEX_SIG_RE.match(s) or not verify_cod_signature(
        box.hmac_secret, b, o, a, w, t, n, s
    ):
        body = """
        <p style="text-align:center;color:#991b1b;font-weight:600;">
          Cryptographic HMAC-SHA256 verification failed.
        </p>
        <p class="note">
          This Payment-on-Delivery QR code is forged, tampered, or belongs to an unknown Smart Parcel Drop-Box.
          No COD funds were released.
        </p>
        """
        return HTMLResponse(
            content=_render_mobile_page("Invalid Payment QR", "SECURITY REJECTED", "#dc2626", body),
            status_code=403,
        )

    existing = db.query(CodPaymentClaim).filter(CodPaymentClaim.nonce == n.lower()).first()
    if existing:
        body = f"""
        <div class="amount">{existing.cod_lkr:,}.00 LKR</div>
        <div class="warn">Already Settled (Replay Protected)</div>
        <div class="row"><span class="k">Settlement Ref</span><span class="v">{html.escape(existing.settlement_ref)}</span></div>
        <div class="row"><span class="k">Box ID</span><span class="v">{html.escape(existing.box_id)}</span></div>
        <div class="row"><span class="k">Order Ref</span><span class="v">{html.escape(existing.batch_ref)}</span></div>
        <div class="row"><span class="k">Verified Mass</span><span class="v">{existing.delta_w_g:+d} g</span></div>
        <div class="row"><span class="k">Status</span><span class="v">{html.escape(existing.status)}</span></div>
        <p class="note">Duplicate scans of a previously settled QR nonce are automatically blocked.</p>
        """
        return HTMLResponse(
            content=_render_mobile_page("Digital COD Receipt", "ALREADY SETTLED", "#d97706", body),
            status_code=200,
        )

    # Valid, unclaimed QR -> show courier confirmation & instant settlement button
    safe_b = html.escape(b)
    safe_o = html.escape(o)
    safe_n = html.escape(n)
    claim_payload_json = (
        json.dumps({"b": b, "o": o, "a": a, "w": w, "t": t, "n": n, "s": s.lower()})
        .replace("<", "\\u003c")
        .replace("\u2028", "\\u2028")
        .replace("\u2029", "\\u2029")
    )

    body = f"""
    <div class="amount">{a:,}.00 LKR</div>
    <div class="row"><span class="k">Drop-Box ID</span><span class="v">{safe_b}</span></div>
    <div class="row"><span class="k">Order / Batch Ref</span><span class="v">{safe_o}</span></div>
    <div class="row"><span class="k">Verified Parcel Mass</span><span class="v">{w:+d} g</span></div>
    <div class="row"><span class="k">Payment Rail</span><span class="v">LankaQR / Digital Escrow</span></div>
    <div class="row"><span class="k">QR Nonce</span><span class="v">{safe_n}</span></div>
    <div class="seal">Hardware Delivery Proof Verified (HMAC-SHA256 OK)</div>
    <button id="settleBtn" class="btn" onclick="claimPayment()">
      Claim {a:,}.00 LKR Instant Payout
    </button>
    <div id="receiptBox"></div>
    <p class="note">Works even when the Drop-Box Wi-Fi is offline — verified cryptographically via hardware device key.</p>
    <script>
      const claimPayload = {claim_payload_json};
      async function claimPayment() {{
        const btn = document.getElementById('settleBtn');
        btn.disabled = true;
        btn.textContent = 'Settling Digital COD Escrow...';
        try {{
          const res = await fetch('/pay/claim/settle', {{
            method: 'POST',
            headers: {{ 'Content-Type': 'application/json' }},
            body: JSON.stringify(claimPayload)
          }});
          const data = await res.json();
          if (res.ok) {{
            btn.style.display = 'none';
            document.getElementById('receiptBox').innerHTML =
              '<div class="seal" style="margin-top:16px;font-size:14px;">' +
              'SETTLED! Ref: ' + data.settlement_ref + '<br>Amount: ' + data.cod_lkr.toLocaleString() + '.00 LKR</div>';
          }} else {{
            btn.textContent = data.detail || 'Claim Failed';
          }}
        }} catch (e) {{
          btn.disabled = false;
          btn.textContent = 'Retry Payout';
        }}
      }}
    </script>
    """
    return HTMLResponse(
        content=_render_mobile_page("Verified COD Payout", "CO3060 SMART DROP-BOX", "#16a34a", body),
        status_code=200,
    )


@router.post("/pay/claim/settle")
def settle_cod_payment(body: SettleRequest, request: Request, db: Session = Depends(get_db)):
    box = db.get(Box, body.b)
    if (
        not box
        or not HEX_NONCE_RE.match(body.n)
        or not HEX_SIG_RE.match(body.s)
        or not verify_cod_signature(box.hmac_secret, body.b, body.o, body.a, body.w, body.t, body.n, body.s)
    ):
        raise HTTPException(status_code=403, detail="Invalid cryptographic HMAC-SHA256 signature")

    norm_nonce = body.n.lower()
    existing = db.query(CodPaymentClaim).filter(CodPaymentClaim.nonce == norm_nonce).first()
    if existing:
        raise HTTPException(
            status_code=409,
            detail=f"Already Settled (Replay Protected) — Ref {existing.settlement_ref}",
        )

    settlement_ref = f"LQR-{uuid.uuid4().hex[:10].upper()}"
    claim = CodPaymentClaim(
        nonce=norm_nonce,
        box_id=box.id,
        batch_ref=body.o,
        cod_lkr=body.a,
        delta_w_g=body.w,
        hmac_hex=body.s.lower(),
        settlement_ref=settlement_ref,
        status="SETTLED_TO_COURIER",
    )
    db.add(claim)

    # Update matching order strictly scoped to this box_id
    ord_obj = db.get(Order, body.o)
    if ord_obj and ord_obj.box_id == box.id:
        if ord_obj.is_cod:
            ord_obj.cod_escrow_status = "SETTLED_TO_COURIER"
        ord_obj.status = "CONSUMED"

    # Append audit event to delivery_events
    db.add(
        DeliveryEvent(
            event_uuid=str(uuid.uuid4()),
            box_id=box.id,
            seq=0,
            event_type="COD_PAID",
            order_ids=body.o,
            delta_w_g=body.w,
            cod_lkr=body.a,
            qr_nonce=norm_nonce,
            detail=f"Digital COD settled via QR ({settlement_ref})",
        )
    )

    try:
        db.commit()
    except IntegrityError:
        db.rollback()
        raise HTTPException(status_code=409, detail="Already Settled (Replay Protected)")

    # Notify the box over MQTT so it automatically dismisses the QR screen
    mqtt_worker = request.app.state.mqtt_worker
    mqtt_cmd = mqtt_worker.publish_box_command(
        complex_id=box.complex_id,
        box_id=box.id,
        action="COD_PAID",
        payload={
            "order_id": body.o,
            "cod_lkr": body.a,
            "nonce": norm_nonce,
            "settlement_ref": settlement_ref,
        },
    )

    return {
        "status": "SETTLED_TO_COURIER",
        "settlement_ref": settlement_ref,
        "box_id": box.id,
        "order_id": body.o,
        "cod_lkr": body.a,
        "delta_w_g": body.w,
        "nonce": norm_nonce,
        "settled_at": utcnow().isoformat(),
        "mqtt_cmd": mqtt_cmd,
    }
