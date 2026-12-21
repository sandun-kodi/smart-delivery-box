import hashlib
import hmac
import socket


def build_canonical_cod_message(
    box_id: str,
    batch_ref: str,
    cod_lkr: int,
    delta_w_g: int,
    ts: int,
    nonce: str,
) -> str:
    """
    Canonical signing string matching firmware/src/qr_payment.cpp byte-for-byte:
      "b|o|a|w|t|n"
    """
    return f"{box_id}|{batch_ref}|{int(cod_lkr)}|{int(delta_w_g)}|{int(ts)}|{nonce}"


def compute_cod_hmac_hex16(
    secret_key: str,
    box_id: str,
    batch_ref: str,
    cod_lkr: int,
    delta_w_g: int,
    ts: int,
    nonce: str,
) -> str:
    """Compute truncated 16-hex-char (64-bit) lowercase HMAC-SHA256 matching ESP32-S3."""
    canonical = build_canonical_cod_message(box_id, batch_ref, cod_lkr, delta_w_g, ts, nonce)
    full_hex = hmac.new(
        secret_key.encode("utf-8"),
        canonical.encode("utf-8"),
        hashlib.sha256,
    ).hexdigest()
    return full_hex[:16]


def verify_cod_signature(
    secret_key: str,
    box_id: str,
    batch_ref: str,
    cod_lkr: int,
    delta_w_g: int,
    ts: int,
    nonce: str,
    provided_hmac_hex: str,
) -> bool:
    """Constant-time verification of the 16-hex-char HMAC-SHA256 signature."""
    if not provided_hmac_hex or len(provided_hmac_hex) != 16:
        return False
    expected = compute_cod_hmac_hex16(secret_key, box_id, batch_ref, cod_lkr, delta_w_g, ts, nonce)
    return hmac.compare_digest(expected, provided_hmac_hex.lower())


def detect_lan_ipv4() -> str:
    """Best-effort detection of the host PC's LAN IPv4 so phones on the same Wi-Fi can scan QRs."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.connect(("8.8.8.8", 80))
        ip = sock.getsockname()[0]
        if ip and not ip.startswith("127."):
            return ip
    except Exception:
        pass
    finally:
        sock.close()
    return "127.0.0.1"
