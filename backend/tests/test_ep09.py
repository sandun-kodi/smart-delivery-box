import asyncio
import json
import sys
from pathlib import Path

import httpx
import pytest
from fastapi.testclient import TestClient

# Allow importing simulator/fleet_sim.py cleanly
REPO_ROOT = Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from app.database import SessionLocal
from app.main import app
from app.models import Complex
from simulator.fleet_sim import run_fleet_simulation


@pytest.fixture(scope="module")
def client():
    with TestClient(app) as c:
        yield c


def test_admin_dashboard_route_and_assets(client: TestClient):
    r_admin = client.get("/admin")
    assert r_admin.status_code == 200
    assert "text/html" in r_admin.headers["content-type"]
    assert "Fleet Operations Center" in r_admin.text
    assert "fleetGrid" in r_admin.text
    assert "btnProvision50" in r_admin.text

    r_js = client.get("/static/admin.js")
    assert r_js.status_code == 200


def test_fleet_provision_idempotent_and_preserves_box14(client: TestClient):
    r1 = client.post("/api/fleet/provision", json={"complex_id": "colombo-heights", "count": 50})
    assert r1.status_code == 200
    b1 = r1.json()
    assert len(b1["virtual_box_ids"]) == 50
    assert "BOX-14" not in b1["virtual_box_ids"]
    assert b1["total_boxes"] >= 51

    # Second call must be idempotent
    r2 = client.post("/api/fleet/provision", json={"complex_id": "colombo-heights", "count": 50})
    assert r2.status_code == 200
    assert r2.json()["provisioned"] == 0

    # Unknown complex returns 404
    r_bad = client.post("/api/fleet/provision", json={"complex_id": "nonexistent-complex", "count": 5})
    assert r_bad.status_code == 404


def test_50_node_fleet_simulator_and_overview_sse(client: TestClient):
    async def _run_sim():
        transport = httpx.ASGITransport(app=app)
        async with httpx.AsyncClient(transport=transport, base_url="http://testserver") as ac:
            return await run_fleet_simulation(
                boxes=50,
                complex_id="colombo-heights",
                transport="http",
                interval=0.02,
                cycles=2,
                http_client=ac,
            )

    summary = asyncio.run(_run_sim())
    assert summary["transport"] == "http"
    assert summary["nodes"] == 50
    assert summary["cycles"] == 2
    assert summary["total_telemetry"] == 100

    # Verify /api/fleet/overview reflects live 51+ box fleet
    r_ov = client.get("/api/fleet/overview?complex_id=colombo-heights")
    assert r_ov.status_code == 200
    ov = r_ov.json()
    assert ov["complex"]["id"] == "colombo-heights"
    assert ov["metrics"]["total_boxes"] >= 51
    assert ov["metrics"]["online_boxes"] >= 50

    box_ids = [b["box_id"] for b in ov["boxes"]]
    assert "BOX-01" in box_ids
    assert "BOX-14" in box_ids
    assert "BOX-51" in box_ids
    # Natural sort order check: BOX-01 before BOX-14 before BOX-51
    assert box_ids.index("BOX-01") < box_ids.index("BOX-14") < box_ids.index("BOX-51")

    # Verify /api/fleet/stream?once=true SSE endpoint
    r_sse = client.get("/api/fleet/stream?complex_id=colombo-heights&once=true")
    assert r_sse.status_code == 200
    assert "text/event-stream" in r_sse.headers["content-type"]
    assert "event: fleet" in r_sse.text
    data_line = next(line for line in r_sse.text.splitlines() if line.startswith("data: "))
    parsed = json.loads(data_line[len("data: "):])
    assert parsed["metrics"]["total_boxes"] >= 51


def test_qa_regression_multi_tenant_provision_isolation(client: TestClient):
    with SessionLocal() as db:
        if not db.get(Complex, "kandy-towers"):
            db.add(Complex(id="kandy-towers", name="Kandy Towers", address="Kandy, Sri Lanka"))
            db.commit()

    r = client.post("/api/fleet/provision", json={"complex_id": "kandy-towers", "count": 3})
    assert r.status_code == 200
    body = r.json()
    assert body["total_boxes"] == 3
    assert len(body["virtual_box_ids"]) == 3
    assert all(bid.startswith("KANDYT-BOX-") for bid in body["virtual_box_ids"])

    ov = client.get("/api/fleet/overview?complex_id=kandy-towers").json()
    assert ov["metrics"]["total_boxes"] == 3
    assert all(b["complex_id"] == "kandy-towers" for b in ov["boxes"])
