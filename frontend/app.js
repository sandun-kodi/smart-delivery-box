(() => {
  "use strict";

  const params = new URLSearchParams(window.location.search);
  const BOX_ID = (params.get("box") || "BOX-14").trim();

  const DEFAULT_PRESETS = {
    small_electronics: [150, 400],
    apparel: [200, 600],
    keyboard_peripherals: [900, 1350],
    books_stationery: [300, 1200],
    heavy_parcel: [1500, 4500],
  };

  let activePresets = { ...DEFAULT_PRESETS };
  let sseSource = null;
  let pollTimer = null;
  let currentMismatchPhotoKey = "";

  // DOM helpers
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
    return d.toLocaleString();
  }

  function showToast(message, variant = "success") {
    const stack = $("toastStack");
    const el = document.createElement("div");
    el.className = `toast ${variant === "error" ? "toast-error" : variant === "warning" ? "toast-warning" : ""}`;
    el.textContent = message;
    stack.appendChild(el);
    setTimeout(() => el.remove(), 4200);
  }

  // API helpers
  async function apiJson(url, options = {}) {
    const res = await fetch(url, {
      headers: { "Content-Type": "application/json", ...(options.headers || {}) },
      ...options,
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) {
      let msg = `Request failed (${res.status})`;
      if (typeof data.detail === "string") {
        msg = data.detail;
      } else if (Array.isArray(data.detail) && data.detail.length > 0 && data.detail[0].msg) {
        msg = data.detail[0].msg;
      }
      throw new Error(msg);
    }
    return data;
  }

  async function sendBoxCommand(action, payload = {}) {
    return apiJson(`/api/boxes/${encodeURIComponent(BOX_ID)}/cmd`, {
      method: "POST",
      body: JSON.stringify({ action, payload }),
    });
  }

  // Renderers
  function renderDashboard(snap) {
    if (!snap || !snap.box) return;
    const box = snap.box;

    if (snap.presets && typeof snap.presets === "object") {
      activePresets = { ...DEFAULT_PRESETS, ...snap.presets };
      updateTolerancePreview();
    }

    $("boxIdBadge").textContent = box.box_id;
    $("residentMeta").textContent = `${box.homeowner_name || "Resident"}${box.apartment_unit ? " · " + box.apartment_unit : ""} · ${box.complex_id}`;

    const mqttBadge = $("mqttBadge");
    mqttBadge.textContent = snap.mqtt_connected ? "MQTT: Connected" : "MQTT: Local Queue";
    mqttBadge.className = `pill ${snap.mqtt_connected ? "pill-success" : "pill-warning"}`;

    // Status pill
    const statusPill = $("boxStatusPill");
    const st = String(box.status || "AVAILABLE");
    statusPill.textContent = st;
    statusPill.className =
      "status-pill " +
      (st === "MISMATCH_HOLD"
        ? "status-mismatch"
        : st === "TAMPER_ALERT"
        ? "status-tamper"
        : st === "OCCUPIED"
        ? "status-occupied"
        : "status-available");

    $("fsmStatePill").textContent = `FSM: ${box.fsm_state || "IDLE"}`;
    $("lastSeenText").textContent = `Last update: ${formatTime(box.last_seen_at)} (${box.online ? "Online" : "Standby"})`;

    // Telemetry metrics
    $("metricWeight").textContent = `${Math.round(Number(box.weight_g || 0))} g`;
    const fill = Math.max(0, Math.min(100, Math.round(Number(box.fill_pct || 0))));
    $("metricFill").textContent = `${fill}%`;
    $("fillProgressBar").style.width = `${fill}%`;
    $("metricHatch").textContent = box.hatch_closed ? "LOCKED" : "OPEN";
    $("metricBattery").textContent = `${Number(box.battery_v || 0).toFixed(1)} V`;

    $("pinStatusPill").textContent = box.pin_configured ? "PIN Active" : "Default PIN";
    $("pinStatusPill").className = `pill ${box.pin_configured ? "pill-success" : "pill-info"}`;

    // Banners
    renderAlertBanners(box, snap.events || []);
    renderOrders(snap.orders || []);
    renderClaims(snap.claims || []);
    renderEvents(snap.events || []);
  }

  function renderAlertBanners(box, events) {
    const mismatchBanner = $("mismatchBanner");
    const tamperBanner = $("tamperBanner");

    if (box.status === "MISMATCH_HOLD") {
      mismatchBanner.classList.remove("hidden");
      const latestMismatch = events.find((e) => e.type === "WEIGHT_MISMATCH") || events[0];
      if (latestMismatch) {
        $("mismatchOrderTag").textContent = latestMismatch.order_ids || "PARCEL HOLD";
        const deltaStr = latestMismatch.delta_w_g ? `Measured ΔW: ${latestMismatch.delta_w_g} g. ` : "";
        const detailStr = latestMismatch.detail ? latestMismatch.detail : "Measured parcel weight fell outside the expected window.";
        $("mismatchDetails").textContent = `${deltaStr}${detailStr}`;

        if (latestMismatch.photo_key) {
          currentMismatchPhotoKey = latestMismatch.photo_key;
          $("mismatchPhotoImg").src = `/api/media/${encodeURIComponent(latestMismatch.photo_key)}`;
          $("mismatchPhotoWrap").classList.remove("hidden");
        } else {
          currentMismatchPhotoKey = "";
          $("mismatchPhotoWrap").classList.add("hidden");
        }
      }
    } else {
      mismatchBanner.classList.add("hidden");
      currentMismatchPhotoKey = "";
    }

    if (box.status === "TAMPER_ALERT") {
      tamperBanner.classList.remove("hidden");
    } else {
      tamperBanner.classList.add("hidden");
    }
  }

  function renderOrders(orders) {
    $("ordersCountText").textContent = `${orders.length} order${orders.length === 1 ? "" : "s"} synced`;
    const list = $("ordersList");
    if (!orders.length) {
      list.innerHTML = `<p class="empty-state">No orders yet. Add a Daraz tracking ID on the left.</p>`;
      return;
    }

    list.innerHTML = orders
      .map((o) => {
        const statusCls =
          o.status === "CONSUMED"
            ? "pill-success"
            : o.status === "MISMATCH_HOLD"
            ? "pill-danger"
            : "pill-info";
        const codBadge = o.is_cod
          ? `<span class="pill pill-warning">COD LKR ${Number(o.cod_amount_lkr || 0).toLocaleString()} · ${escapeHtml(o.cod_escrow_status)}</span>`
          : `<span class="pill pill-muted">Prepaid</span>`;
        const otpBadge = o.otp_pin
          ? `<span class="pill pill-muted">Rider OTP: ${escapeHtml(o.otp_pin)}</span>`
          : "";
        const delBtn =
          o.status === "PENDING"
            ? `<button type="button" class="btn btn-ghost btn-sm" data-delete-order="${escapeHtml(o.order_id)}">Remove</button>`
            : "";

        return `
          <div class="item-card">
            <div class="item-top">
              <span class="item-title">${escapeHtml(o.label)} <span style="color:var(--muted);font-weight:500;">(${escapeHtml(o.order_id)})</span></span>
              <span class="pill ${statusCls}">${escapeHtml(o.status)}</span>
            </div>
            <div class="item-meta">
              <span>Window: ${Math.round(o.w_min_g)}–${Math.round(o.w_max_g)} g</span>
              ${codBadge}
              ${otpBadge}
            </div>
            ${delBtn ? `<div class="item-actions">${delBtn}</div>` : ""}
          </div>
        `;
      })
      .join("");
  }

  function renderClaims(claims) {
    $("claimsCountText").textContent = `${claims.length} settled payment${claims.length === 1 ? "" : "s"}`;
    const list = $("claimsList");
    if (!claims.length) {
      list.innerHTML = `<p class="empty-state">No COD payments settled yet. Receipts appear here once the courier scans the Box QR.</p>`;
      return;
    }

    list.innerHTML = claims
      .map(
        (c) => `
        <div class="item-card">
          <div class="item-top">
            <span class="item-title">LKR ${Number(c.cod_lkr || 0).toLocaleString()} — ${escapeHtml(c.batch_ref)}</span>
            <span class="pill pill-success">${escapeHtml(c.status)}</span>
          </div>
          <div class="item-meta">
            <span>Receipt: <strong>${escapeHtml(c.settlement_ref)}</strong></span>
            <span>ΔW: ${Math.round(Number(c.delta_w_g || 0))} g</span>
            <span>${escapeHtml(formatTime(c.claimed_at))}</span>
          </div>
        </div>
      `
      )
      .join("");
  }

  function renderEvents(events) {
    const list = $("eventsList");
    if (!events.length) {
      list.innerHTML = `<p class="empty-state">Waiting for delivery events from ${escapeHtml(BOX_ID)}…</p>`;
      return;
    }

    list.innerHTML = events
      .map((e) => {
        const isDanger =
          e.type === "WEIGHT_MISMATCH" ||
          e.type === "TAMPER_ALERT" ||
          e.type === "PIN_LOCKOUT_TAMPER" ||
          e.type === "TAMPER_ALARM";
        const badgeCls = isDanger
          ? "pill-danger"
          : e.type === "COD_QR_ISSUED"
          ? "pill-warning"
          : "pill-success";
        const photoBtn = e.photo_key
          ? `<button type="button" class="btn btn-ghost btn-sm" data-view-photo="${escapeHtml(e.photo_key)}" data-photo-caption="${escapeHtml(
              `${e.type} · ${e.order_ids || BOX_ID} · ΔW ${e.delta_w_g}g`
            )}">📷 View PoD Photo</button>`
          : "";

        return `
          <div class="item-card">
            <div class="item-top">
              <span class="pill ${badgeCls}">${escapeHtml(e.type)}</span>
              <span style="font-size:0.76rem;color:var(--muted);">${escapeHtml(formatTime(e.created_at))}</span>
            </div>
            <div class="item-meta">
              ${e.order_ids ? `<span>Orders: <strong>${escapeHtml(e.order_ids)}</strong></span>` : ""}
              ${e.delta_w_g ? `<span>ΔW: <strong>${Math.round(e.delta_w_g)} g</strong></span>` : ""}
              ${e.cod_lkr ? `<span>COD: <strong>LKR ${Number(e.cod_lkr).toLocaleString()}</strong></span>` : ""}
              ${e.detail ? `<span>${escapeHtml(e.detail)}</span>` : ""}
            </div>
            ${photoBtn ? `<div class="item-actions">${photoBtn}</div>` : ""}
          </div>
        `;
      })
      .join("");
  }

  // Modal helpers
  function openPhotoModal(photoKey, caption) {
    if (!photoKey) return;
    $("modalPhotoImg").src = `/api/media/${encodeURIComponent(photoKey)}`;
    $("modalPhotoCaption").textContent = caption || photoKey;
    $("photoModal").classList.remove("hidden");
  }

  function closePhotoModal() {
    $("photoModal").classList.add("hidden");
  }

  // Form helpers
  function updateTolerancePreview() {
    const presetKey = $("presetSelect").value;
    const customRow = $("customWeightRow");
    if (presetKey === "custom") {
      customRow.classList.remove("hidden");
      const wMin = $("wMinInput").value || "?";
      const wMax = $("wMaxInput").value || "?";
      $("toleranceRangeText").textContent = `${wMin} g — ${wMax} g (Custom)`;
    } else {
      customRow.classList.add("hidden");
      const bounds = activePresets[presetKey] || [150, 400];
      $("toleranceRangeText").textContent = `${bounds[0]} g — ${bounds[1]} g (Auto Packaging Buffer)`;
    }
  }

  async function refreshDashboard() {
    try {
      const snap = await apiJson(`/api/boxes/${encodeURIComponent(BOX_ID)}/dashboard`);
      if (!sseSource) {
        $("streamBadge").textContent = "● Polling";
        $("streamBadge").className = "pill pill-warning";
      }
      renderDashboard(snap);
    } catch (err) {
      $("streamBadge").textContent = "● Offline";
      $("streamBadge").className = "pill pill-danger";
    }
  }

  function startLiveFeed() {
    if (typeof EventSource !== "undefined") {
      if (sseSource) sseSource.close();
      sseSource = new EventSource(`/api/boxes/${encodeURIComponent(BOX_ID)}/stream`);
      sseSource.addEventListener("snapshot", (evt) => {
        try {
          const snap = JSON.parse(evt.data);
          $("streamBadge").textContent = "● Live SSE";
          $("streamBadge").className = "pill pill-success";
          renderDashboard(snap);
        } catch (_) {
          // ignore malformed frame
        }
      });
      sseSource.onerror = () => {
        $("streamBadge").textContent = "● Polling";
        $("streamBadge").className = "pill pill-warning";
        if (sseSource) {
          sseSource.close();
          sseSource = null;
        }
        if (!pollTimer) {
          pollTimer = setInterval(refreshDashboard, 2500);
        }
      };
    } else {
      $("streamBadge").textContent = "● Polling";
      $("streamBadge").className = "pill pill-warning";
      pollTimer = setInterval(refreshDashboard, 2500);
    }
  }

  // Wire up UI events
  $("presetSelect").addEventListener("change", updateTolerancePreview);
  $("wMinInput").addEventListener("input", updateTolerancePreview);
  $("wMaxInput").addEventListener("input", updateTolerancePreview);

  $("isCodToggle").addEventListener("change", (e) => {
    $("codAmountWrap").classList.toggle("hidden", !e.target.checked);
  });

  $("btnGenOtp").addEventListener("click", () => {
    const code = String(Math.floor(100000 + Math.random() * 900000));
    $("otpPinInput").value = code;
    showToast(`Generated Courier One-Time PIN: ${code}`);
  });

  $("addOrderForm").addEventListener("submit", async (e) => {
    e.preventDefault();
    const presetVal = $("presetSelect").value;
    const isCod = $("isCodToggle").checked;
    const body = {
      order_id: $("orderIdInput").value.trim(),
      box_id: BOX_ID,
      label: $("orderLabelInput").value.trim(),
      is_cod: isCod,
      cod_amount_lkr: isCod ? Number($("codAmountInput").value || 0) : 0,
      otp_pin: $("otpPinInput").value.trim(),
    };

    if (presetVal === "custom") {
      const wMin = Number($("wMinInput").value);
      const wMax = Number($("wMaxInput").value);
      if (!Number.isFinite(wMin) || !Number.isFinite(wMax) || wMin < 10 || wMax > 10000 || wMin >= wMax) {
        showToast("Enter valid custom weight bounds (10–10000 g, Min < Max).", "error");
        return;
      }
      body.w_min_g = wMin;
      body.w_max_g = wMax;
    } else {
      body.preset = presetVal;
    }

    if (isCod && (!Number.isFinite(body.cod_amount_lkr) || body.cod_amount_lkr <= 0)) {
      showToast("Enter a valid COD amount greater than 0 LKR.", "error");
      return;
    }

    const btn = $("btnSubmitOrder");
    btn.disabled = true;
    try {
      await apiJson("/api/orders", { method: "POST", body: JSON.stringify(body) });
      showToast(`Order ${body.order_id} saved & synced to ${BOX_ID}!`);
      $("addOrderForm").reset();
      $("codAmountWrap").classList.add("hidden");
      updateTolerancePreview();
      await refreshDashboard();
    } catch (err) {
      showToast(err.message, "error");
    } finally {
      btn.disabled = false;
    }
  });

  $("pinUpdateForm").addEventListener("submit", async (e) => {
    e.preventDefault();
    const pin = $("newPinInput").value.trim();
    const confirmPin = $("confirmPinInput").value.trim();
    if (pin !== confirmPin) {
      showToast("PINs do not match!", "error");
      return;
    }
    if (!/^\d{4,8}$/.test(pin)) {
      showToast("PIN must be 4 to 8 numeric digits.", "error");
      return;
    }

    const btn = $("btnUpdatePin");
    btn.disabled = true;
    try {
      await apiJson(`/api/boxes/${encodeURIComponent(BOX_ID)}/pin`, {
        method: "POST",
        body: JSON.stringify({ pin }),
      });
      $("pinUpdateForm").reset();
      showToast(`Salted SHA-256 PIN hash pushed to ${BOX_ID}!`);
      await refreshDashboard();
    } catch (err) {
      showToast(err.message, "error");
    } finally {
      btn.disabled = false;
    }
  });

  async function withButtonLock(btn, fn) {
    if (!btn) return fn();
    btn.disabled = true;
    try {
      await fn();
    } finally {
      btn.disabled = false;
    }
  }

  $("btnRemoteUnlock").addEventListener("click", () =>
    withButtonLock($("btnRemoteUnlock"), async () => {
      try {
        await sendBoxCommand("REMOTE_UNLOCK");
        showToast(`Remote Unlock sent to ${BOX_ID}!`);
      } catch (err) {
        showToast(err.message, "error");
      }
    })
  );

  $("btnApproveCodQr").addEventListener("click", () =>
    withButtonLock($("btnApproveCodQr"), async () => {
      try {
        await sendBoxCommand("REMOTE_COD_OVERRIDE", { approved_by: "homeowner" });
        showToast(`Approved! ${BOX_ID} will turn Green & display the COD Payment QR.`);
      } catch (err) {
        showToast(err.message, "error");
      }
    })
  );

  $("btnReopenHatch").addEventListener("click", () =>
    withButtonLock($("btnReopenHatch"), async () => {
      try {
        await sendBoxCommand("REMOTE_REOPEN", { reason: "homeowner_mismatch_reopen" });
        showToast(`Re-Open Hatch command sent to ${BOX_ID}.`);
      } catch (err) {
        showToast(err.message, "error");
      }
    })
  );

  $("btnRejectMismatch").addEventListener("click", () => {
    showToast("Delivery kept in MISMATCH_HOLD. Payment QR remains blocked.", "warning");
  });

  $("btnViewMismatchPhoto").addEventListener("click", () => {
    openPhotoModal(currentMismatchPhotoKey, `Weight Mismatch Evidence — ${BOX_ID}`);
  });

  $("btnRefreshNow").addEventListener("click", refreshDashboard);
  $("btnClosePhotoModal").addEventListener("click", closePhotoModal);
  $("photoModalBackdrop").addEventListener("click", closePhotoModal);

  // Delegated click handlers for orders delete and event PoD photo view
  $("ordersList").addEventListener("click", async (e) => {
    const btn = e.target.closest("[data-delete-order]");
    if (!btn) return;
    const oid = btn.getAttribute("data-delete-order");
    await withButtonLock(btn, async () => {
      try {
        await apiJson(`/api/orders/${encodeURIComponent(oid)}`, { method: "DELETE" });
        showToast(`Removed order ${oid}.`);
        await refreshDashboard();
      } catch (err) {
        showToast(err.message, "error");
      }
    });
  });

  // Sync dynamic box labels when ?box=... is passed
  $("btnSubmitOrder").textContent = `+ Save & Sync Order to ${BOX_ID}`;
  $("btnUpdatePin").textContent = `🔐 Rotate User-Known PIN on ${BOX_ID}`;

  $("eventsList").addEventListener("click", (e) => {
    const btn = e.target.closest("[data-view-photo]");
    if (!btn) return;
    openPhotoModal(btn.getAttribute("data-view-photo"), btn.getAttribute("data-photo-caption"));
  });

  // Boot
  updateTolerancePreview();
  refreshDashboard();
  startLiveFeed();
})();
