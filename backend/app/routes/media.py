import re
import uuid
from fastapi import APIRouter, HTTPException, Request
from fastapi.responses import FileResponse
from pydantic import BaseModel

from app.config import MEDIA_DIR

router = APIRouter(prefix="/api/media", tags=["Media (PoD Photos)"])

SAFE_KEY_RE = re.compile(r"^[A-Za-z0-9_.-]{4,120}$")


class PresignRequest(BaseModel):
    box_id: str = "BOX-14"
    order_id: str = "BATCH"


@router.post("/presign")
def create_presigned_upload(body: PresignRequest, request: Request):
    """Issues a presigned-style direct upload URL for ESP32-S3 PoD JPEG images."""
    safe_box = re.sub(r"[^A-Za-z0-9_-]", "", body.box_id)[:24] or "BOX"
    safe_ord = re.sub(r"[^A-Za-z0-9_-]", "", body.order_id)[:32] or "POD"
    photo_key = f"{safe_box}_{safe_ord}_{uuid.uuid4().hex[:10]}.jpg"
    base_url = str(request.base_url).rstrip("/")
    return {
        "photo_key": photo_key,
        "upload_url": f"{base_url}/api/media/upload/{photo_key}",
        "public_url": f"{base_url}/api/media/{photo_key}",
    }


@router.put("/upload/{photo_key}")
@router.post("/upload/{photo_key}")
async def upload_pod_jpeg(photo_key: str, request: Request):
    if not SAFE_KEY_RE.match(photo_key) or ".." in photo_key:
        raise HTTPException(status_code=400, detail="Invalid photo_key")

    data = await request.body()
    if len(data) < 4:
        raise HTTPException(status_code=400, detail="Empty JPEG payload")
    if len(data) > 2 * 1024 * 1024:
        raise HTTPException(status_code=413, detail="JPEG exceeds 2 MB limit")
    # Verify JPEG SOI (FFD8) & EOI (FFD9) markers
    if not (data[0] == 0xFF and data[1] == 0xD8 and data[-2] == 0xFF and data[-1] == 0xD9):
        raise HTTPException(status_code=415, detail="Payload is not a valid JPEG (missing FFD8/FFD9 markers)")

    dest = (MEDIA_DIR / photo_key).resolve()
    if MEDIA_DIR.resolve() not in dest.parents:
        raise HTTPException(status_code=400, detail="Invalid media path")

    dest.write_bytes(data)
    return {"photo_key": photo_key, "bytes_saved": len(data)}


@router.get("/{photo_key}")
def get_pod_jpeg(photo_key: str):
    if not SAFE_KEY_RE.match(photo_key) or ".." in photo_key:
        raise HTTPException(status_code=400, detail="Invalid photo_key")
    target = (MEDIA_DIR / photo_key).resolve()
    if MEDIA_DIR.resolve() not in target.parents or not target.is_file():
        raise HTTPException(status_code=404, detail="PoD photo not found")
    return FileResponse(path=target, media_type="image/jpeg")
