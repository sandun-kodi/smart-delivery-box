(() => {
  "use strict";

  const params = new URLSearchParams(window.location.search);
  const COMPLEX_ID = (params.get("complex") || "colombo-heights").trim();

  let currentFilter = "ALL";
  let searchQuery = "";
  let latestSnapshot = null;
  let sseSource = null;
  let pollTimer = null;

  const $ = (id) => document.getElementById(id);

  function escapeHtml(str) {
    return String(str ?? "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function formatTime(iso) {
    if (!iso) return "—";
    const d = new Date(iso);
    if (Number.isNaN(d.getTime())) return String(iso);
    return d.toLocaleTimeString();
  }

  function showToast(message, variant = "success") {
    const stack = $("toastStack");
    const el = document.createElement("div");
    el.className = `toast ${variant === "error" ? "toast-error" : variant === "warning" ? "toast-warning" : ""}`;
    el.textContent = message;
    stack.appendChild(el);
    setTimeout(() => el.remove(), 4200);
  }

  async function apiJson(url, options = {}) {
    const res = await fetch(url, {
      headers: { "Content-Type": "application/json", ...(options.headers || {}) },
      ...options,
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) {
      let msg = `Request failed (${res.status})`;
      if (typeof data.detail === "string") msg = data.detail;
      else if (Array.isArray(data.detail) && data.detail[0]?.msg) msg = data.detail[0].msg;
      throw new Error(msg);
    }
    return data;
  }

  function renderOverview(snap) {
    if (!snap || !snap.metrics) return;
    latestSnapshot = snap;

    const cpx = snap.complex || {};
    const m = snap.metrics;

    $("complexName").textContent = cpx.name || "Fleet Operations Center";
    $("complexSub").textContent = `${cpx.address || ""} · Tenant: ${cpx.id || COMPLEX_ID}`;

    const mqttBadge = $("adminMqttBadge");
    mqttBadge.textContent = snap.mqtt_connected ? "MQTT: Connected" : "MQTT: HTTP Fallback";
    mqttBadge.className = `pill ${snap.mqtt_connected ? "pill-success" : "pill-warning"}`;

    $("kpiOnline").textContent = `${m.online_boxes} / ${m.total_boxes}`;
    $("kpiAvgFill").textContent = `Avg Fill: ${m.avg_fill_pct}%`;
    $("kpiOccupancy").textContent = `${m.occupied_boxes} / ${m.available_boxes}`;
    $("kpiPendingOrders").textContent = `${m.pending_orders_count} pending order${m.pending_orders_count === 1 ? "" : "s"}`;

    const totalAlerts = Number(m.mismatch_boxes || 0) + Number(m.tamper_boxes || 0);
    $("kpiAlerts").textContent = String(totalAlerts);
    $("kpiAlertBreakdown").textContent = `${m.mismatch_boxes} mismatch · ${m.tamper_boxes} tamper`;

    $("kpiLowBatt").textContent = String(m.low_battery_boxes || 0);
    $("kpiDeliveries").textContent = String(m.total_deliveries || 0);
    $("kpiCodLkr").textContent = `LKR ${Number(m.total_cod_settled_lkr || 0).toLocaleString()}`;
    $("kpiCodCount").textContent = `${m.settled_claims_count || 0} LankaQR receipt${m.settled_claims_count === 1 ? "" : "s"}`;

    renderGrid(snap.boxes || []);
    renderAlerts(snap.alerts || []);
  }

  function renderGrid(boxes) {
    const q = searchQuery.toLowerCase();
    const filtered = boxes.filter((b) => {
      if (currentFilter === "LOW_BATTERY" && !b.low_battery) return false;
      if (currentFilter !== "ALL" && currentFilter !== "LOW_BATTERY" && b.status !== currentFilter) return false;
      if (q) {
        const hay = `${b.box_id} ${b.apartment_unit} ${b.homeowner_name} ${b.status}`.toLowerCase();
        if (!hay.includes(q)) return false;
      }
      return true;
    });

    $("gridCountText").textContent = `Showing ${filtered.length} of ${boxes.length} boxes · Click any tile to open its Resident Portal`;
    const grid = $("fleetGrid");
    if (!filtered.length) {
      grid.innerHTML = `<p class="empty-state">No boxes match the current filter.</p>`;
      return;
    }

    grid.innerHTML = filtered
      .map((b) => {
        const st = String(b.status || "AVAILABLE");
        const tileCls =
          st === "MISMATCH_HOLD"
            ? "box-tile-mismatch"
            : st === "TAMPER_ALERT"
            ? "box-tile-tamper"
            : st === "OCCUPIED"
            ? "box-tile-occupied"
            : "box-tile-available";

        const badgeCls =
          st === "MISMATCH_HOLD"
            ? "pill-danger"
            : st === "TAMPER_ALERT"
            ? "pill-warning"
            : st === "OCCUPIED"
            ? "pill-info"
            : "pill-success";

        const fill = Math.max(0, Math.min(100, Math.round(Number(b.fill_pct || 0))));
        const battCls = b.low_battery ? "batt-low" : "";
        const wokwiTag = b.box_id === "BOX-14" ? `<span class="pill pill-info" style="font-size:0.66rem;padding:2px 6px;">WOKWI</span>` : "";

        return `
          <a class="box-tile ${tileCls}" href="/?box=${encodeURIComponent(b.box_id)}">
            <div class="box-tile-head">
              <strong>${escapeHtml(b.box_id)}</strong>
              ${wokwiTag}
              <span class="online-dot ${b.online ? "dot-on" : "dot-off"}" title="${b.online ? "Online" : "Standby"}"></span>
            </div>
            <div class="box-tile-unit">${escapeHtml(b.apartment_unit)}</div>
            <div class="box-tile-status">
              <span class="pill ${badgeCls}" style="font-size:0.68rem;padding:2px 7px;">${escapeHtml(st)}</span>
            </div>
            <div class="progress-track" style="margin:6px 0 4px;">
              <div class="progress-bar" style="width:${fill}%"></div>
            </div>
            <div class="box-tile-foot">
              <span>${Math.round(Number(b.weight_g || 0))}g · ${fill}%</span>
              <span class="${battCls}">${Number(b.battery_v || 0).toFixed(1)}V</span>
            </div>
          </a>
        `;
      })
      .join("");
  }

  function renderAlerts(alerts) {
    const list = $("fleetAlertsList");
    if (!alerts.length) {
      list.innerHTML = `<p class="empty-state">No complex events recorded yet.</p>`;
      return;
    }

    list.innerHTML = alerts
      .map((a) => {
        const isDanger =
          a.type === "WEIGHT_MISMATCH" ||
          a.type === "TAMPER_ALERT" ||
          a.type === "PIN_LOCKOUT_TAMPER";
        const badgeCls = isDanger
          ? "pill-danger"
          : a.type === "COD_QR_ISSUED"
          ? "pill-warning"
          : "pill-success";

        return `
          <div class="item-card">
            <div class="item-top">
              <span class="pill ${badgeCls}">${escapeHtml(a.type)}</span>
              <a href="/?box=${encodeURIComponent(a.box_id)}" class="pill pill-muted" style="text-decoration:none;">${escapeHtml(a.box_id)}</a>
            </div>
            <div class="item-meta">
              ${a.delta_w_g ? `<span>ΔW: <strong>${Math.round(a.delta_w_g)}g</strong></span>` : ""}
              ${a.cod_lkr ? `<span>COD: <strong>LKR ${Number(a.cod_lkr).toLocaleString()}</strong></span>` : ""}
              ${a.detail ? `<span>${escapeHtml(a.detail)}</span>` : ""}
              <span>${escapeHtml(formatTime(a.created_at))}</span>
            </div>
          </div>
        `;
      })
      .join("");
  }

  async function refreshOverview() {
    try {
      const snap = await apiJson(`/api/fleet/overview?complex_id=${encodeURIComponent(COMPLEX_ID)}`);
      if (!sseSource) {
        $("adminStreamBadge").textContent = "● Polling";
        $("adminStreamBadge").className = "pill pill-warning";
      }
      renderOverview(snap);
    } catch (_) {
      $("adminStreamBadge").textContent = "● Offline";
      $("adminStreamBadge").className = "pill pill-danger";
    }
  }

  function startStream() {
    if (typeof EventSource !== "undefined") {
      if (sseSource) sseSource.close();
      sseSource = new EventSource(`/api/fleet/stream?complex_id=${encodeURIComponent(COMPLEX_ID)}`);
      sseSource.addEventListener("fleet", (evt) => {
        try {
          const snap = JSON.parse(evt.data);
          $("adminStreamBadge").textContent = "● Live SSE";
          $("adminStreamBadge").className = "pill pill-success";
          renderOverview(snap);
        } catch (_) {
          // ignore malformed frame
        }
      });
      sseSource.onerror = () => {
        $("adminStreamBadge").textContent = "● Polling";
        $("adminStreamBadge").className = "pill pill-warning";
        if (sseSource) {
          sseSource.close();
          sseSource = null;
        }
        if (!pollTimer) {
          pollTimer = setInterval(refreshOverview, 2500);
        }
      };
    } else {
      $("adminStreamBadge").textContent = "● Polling";
      $("adminStreamBadge").className = "pill pill-warning";
      pollTimer = setInterval(refreshOverview, 2500);
    }
  }

  // Filters & Search
  $("filterPills").addEventListener("click", (e) => {
    const btn = e.target.closest("[data-filter]");
    if (!btn) return;
    currentFilter = btn.getAttribute("data-filter");
    $("filterPills").querySelectorAll("[data-filter]").forEach((el) => {
      el.className = el === btn ? "btn btn-primary btn-sm" : "btn btn-ghost btn-sm";
    });
    if (latestSnapshot) renderGrid(latestSnapshot.boxes || []);
  });

  $("boxSearchInput").addEventListener("input", (e) => {
    searchQuery = e.target.value.trim();
    if (latestSnapshot) renderGrid(latestSnapshot.boxes || []);
  });

  $("btnProvision50").addEventListener("click", async () => {
    const btn = $("btnProvision50");
    btn.disabled = true;
    try {
      const res = await apiJson("/api/fleet/provision", {
        method: "POST",
        body: JSON.stringify({ complex_id: COMPLEX_ID, count: 50 }),
      });
      showToast(`Fleet ready: ${res.total_boxes} total boxes (${res.provisioned} newly provisioned).`);
      await refreshOverview();
    } catch (err) {
      showToast(err.message, "error");
    } finally {
      btn.disabled = false;
    }
  });

  refreshOverview();
  startStream();
})();
