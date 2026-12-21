from contextlib import asynccontextmanager
from pathlib import Path
from fastapi import FastAPI
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, JSONResponse
from fastapi.staticfiles import StaticFiles

from app.config import DATABASE_URL, MQTT_HOST, MQTT_PORT
from app.database import SessionLocal, init_db
from app.mqtt_worker import MqttWorker
from app.routes import boxes, fleet, media, orders, pay_claim

FRONTEND_DIR = Path(__file__).resolve().parents[2] / "frontend"


@asynccontextmanager
async def lifespan(app: FastAPI):
    init_db()
    worker = MqttWorker(SessionLocal)
    app.state.mqtt_worker = worker
    worker.start()
    yield
    worker.stop()


app = FastAPI(
    title="CO3060 Smart Parcel Drop-Box Cloud API",
    version="0.9.0",
    description="Multi-tenant cloud backend, MQTT ingestion worker, PoD media plane, Resident PWA, and Fleet Admin Dashboard.",
    lifespan=lifespan,
)

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)

app.include_router(orders.router)
app.include_router(boxes.router)
app.include_router(fleet.router)
app.include_router(media.router)
app.include_router(pay_claim.router)

if FRONTEND_DIR.is_dir():
    app.mount("/static", StaticFiles(directory=str(FRONTEND_DIR)), name="frontend-static")


@app.get("/", include_in_schema=False)
def serve_homeowner_portal():
    index_file = FRONTEND_DIR / "index.html"
    if index_file.is_file():
        return FileResponse(str(index_file), media_type="text/html")
    return JSONResponse({"message": "Frontend not built yet", "docs": "/docs"})


@app.get("/admin", include_in_schema=False)
def serve_fleet_admin_dashboard():
    admin_file = FRONTEND_DIR / "admin.html"
    if admin_file.is_file():
        return FileResponse(str(admin_file), media_type="text/html")
    return JSONResponse({"message": "Admin dashboard not built yet", "docs": "/docs"})


@app.get("/manifest.json", include_in_schema=False)
def serve_pwa_manifest():
    manifest_file = FRONTEND_DIR / "manifest.json"
    if manifest_file.is_file():
        return FileResponse(str(manifest_file), media_type="application/manifest+json")
    return JSONResponse({"error": "manifest.json not found"}, status_code=404)


@app.get("/health", tags=["Health"])
def health_check():
    worker = getattr(app.state, "mqtt_worker", None)
    return {
        "status": "ok",
        "database": "postgresql" if DATABASE_URL.startswith("postgresql") else "sqlite",
        "mqtt_broker": f"{MQTT_HOST}:{MQTT_PORT}",
        "mqtt_connected": bool(worker and worker.connected),
    }
