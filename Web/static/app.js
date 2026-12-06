"use strict";
const config = JSON.parse(document.getElementById("client-config").textContent);
const $ = (id) => document.getElementById(id);
const labels = {normal: "Bình thường", watch: "Theo dõi", warning: "Cảnh báo", danger: "Nguy hiểm", unknown: "Chưa có dữ liệu"};
let state = null, selected = null, map = null, markers = new Map(), fitted = false, feedFailed = false;
const defaultThresholds = {watch_cm: 10, warning_cm: 20, danger_cm: 40};
let userThresholds = {...defaultThresholds};
try {
  const saved = JSON.parse(localStorage.getItem("floodwatch_thresholds") || "null");
  if (saved && 0 < saved.watch_cm && saved.watch_cm < saved.warning_cm &&
      saved.warning_cm < saved.danger_cm && saved.danger_cm <= 1000) {
    userThresholds = {
      watch_cm: Number(saved.watch_cm),
      warning_cm: Number(saved.warning_cm),
      danger_cm: Number(saved.danger_cm),
    };
  }
} catch (_) {}

function applyUserThresholds() {
  if (!state || !Array.isArray(state.devices)) return;
  state.thresholds = {...userThresholds};
  for (const d of state.devices) {
    if (typeof d.water_level_cm === "number" && Number.isFinite(d.water_level_cm) && d.water_level_cm >= 0) {
      if (d.water_level_cm >= userThresholds.danger_cm) d.level = "danger";
      else if (d.water_level_cm >= userThresholds.warning_cm) d.level = "warning";
      else if (d.water_level_cm >= userThresholds.watch_cm) d.level = "watch";
      else d.level = "normal";
    } else {
      d.level = "unknown";
    }
  }
  if ($("legend-watch")) $("legend-watch").innerHTML = `<i class="watch"></i>Theo dõi (≥ ${userThresholds.watch_cm}cm)`;
  if ($("legend-warning")) $("legend-warning").innerHTML = `<i class="warning"></i>Cảnh báo (≥ ${userThresholds.warning_cm}cm)`;
  if ($("legend-danger")) $("legend-danger").innerHTML = `<i class="danger"></i>Nguy hiểm (≥ ${userThresholds.danger_cm}cm)`;
}
const escape = (value) => String(value).replace(/[&<>"']/g, (c) => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;","'":"&#39;"}[c]));
const time = (ms) => ms ? new Date(ms).toLocaleString("vi-VN") : "Chưa có bản tin";
const water = (d) => d.water_level_cm === null ? "—" : escape(d.water_level_cm);
const badge = (d) => `<span class="badge ${d.level}">${labels[d.level]}</span>`;
const position = (d) => d.lat !== null && d.lng !== null;
const sensorWater = (d) => d.water_source === "jsn_sr04t";
const waterNote = (d) => sensorWater(d)
  ? (d.water_valid && !feedFailed ? "Mực nước đo bằng JSN-SR04T" : "JSN-SR04T · Chưa có số đo hợp lệ mới")
  : "Mực nước mô phỏng · Giá trị tĩnh";
const sensorDetail = (d) => sensorWater(d)
  ? `<div><span>Khoảng cách cảm biến</span><b>${Number.isFinite(d.distance_cm) ? escape(d.distance_cm) + " cm" : "—"}</b></div><div><span>Độ cao lắp đặt</span><b>${Number.isFinite(d.sensor_height_cm) ? escape(d.sensor_height_cm) + " cm" : "—"}</b></div>` : "";

$("source-badge").textContent = config.demo ? "CHẾ ĐỘ MÔ PHỎNG · Dữ liệu mẫu trên máy" : "FIREBASE · Dữ liệu trạm quan trắc";

function render() {
  if (!state) return;
  applyUserThresholds();
  const query = $("search").value.trim().toLocaleLowerCase("vi");
  const devices = state.devices.filter(d => `${d.name} ${d.id}`.toLocaleLowerCase("vi").includes(query));
  $("total").textContent = state.devices.length;
  $("online").textContent = feedFailed ? "—" : state.devices.filter(d => d.online).length;
  $("alerts").textContent = state.devices.filter(d => ["watch", "warning", "danger"].includes(d.level)).length;
  $("device-count").textContent = `${devices.length} thiết bị`;
  $("device-list").replaceChildren();
  if (!devices.length) {
    const empty = document.createElement("p"); empty.className = "muted";
    empty.textContent = state.devices.length ? "Không tìm thấy thiết bị phù hợp." : "Chưa có thiết bị. Hãy thêm cấu hình trạm vào Firebase.";
    $("device-list").append(empty);
  }
  for (const d of devices) {
    const button = document.createElement("button");
    button.className = `device-card${selected === d.id ? " selected" : ""}`;
    button.setAttribute("aria-pressed", String(selected === d.id));
    button.innerHTML = `<div class="card-top"><span class="device-name">${escape(d.name)}</span><span class="status-dot ${d.online && !feedFailed ? "live" : ""}"></span></div><div class="small">${feedFailed ? "Chưa xác nhận kết nối" : d.online ? "Đang kết nối" : "Chưa kết nối / ngoại tuyến"} · ${d.gps_valid && !feedFailed ? "GPS hợp lệ" : "Chưa có GPS mới"}</div><div class="water-row"><span class="water-value">${water(d)}<span class="unit">cm</span></span>${badge(d)}</div><div class="small">${waterNote(d)}</div>`;
    button.addEventListener("click", () => select(d.id));
    $("device-list").append(button);
  }
  const current = state.devices.find(d => d.id === selected);
  $("detail").hidden = !current;
  if (current) {
    const coords = position(current) ? `${current.lat.toFixed(6)}, ${current.lng.toFixed(6)}` : "Đang chờ GPS";
    $("detail").innerHTML = `<div class="eyebrow">CHI TIẾT TRẠM</div><h2>${escape(current.name)}</h2><div class="detail-water"><span class="water-value">${water(current)}<span class="unit">cm</span></span>${badge(current)}</div><div class="small">${waterNote(current)}</div><div class="detail-meta"><div><span>Kết nối Wi-Fi</span><b>${current.online && !feedFailed ? "Đã kết nối" : "Ngoại tuyến"}</b></div><div><span>GPS</span><b>${current.gps_valid && !feedFailed ? "Đã định vị" : "Chưa có định vị mới"}</b></div><div><span>Cảm biến nước</span><b>${current.water_valid && !feedFailed ? "Hoạt động tốt" : "Chưa có số đo hợp lệ"}</b></div>${sensorDetail(current)}<div><span>Tọa độ</span><b>${coords}</b></div><div><span>Vệ tinh</span><b>${escape(current.satellites)}</b></div><div><span>Bản tin gần nhất</span><b>${time(current.updated_at)}</b></div><div><span>Định vị gần nhất</span><b>${time(current.fix_at)}</b></div></div>`;
  }
  updateMarkers(devices);
}

// Leaflet and its styles are served locally, including over LAN.
const tileSources = {
  google_street: {
    url: "https://{s}.google.com/vt/lyrs=m&x={x}&y={y}&z={z}",
    subdomains: ["mt0", "mt1", "mt2", "mt3"],
    maxZoom: 20,
    maxNativeZoom: 19,
    attribution: '&copy; <a href="https://maps.google.com/" target="_blank" rel="noopener">Google Maps</a>',
  },
  google_sat: {
    url: "https://{s}.google.com/vt/lyrs=y&x={x}&y={y}&z={z}",
    subdomains: ["mt0", "mt1", "mt2", "mt3"],
    maxZoom: 20,
    maxNativeZoom: 18,
    attribution: '&copy; <a href="https://maps.google.com/" target="_blank" rel="noopener">Google Maps</a>',
  },
  carto: {
    url: "https://{s}.basemaps.cartocdn.com/rastertiles/voyager/{z}/{x}/{y}{r}.png",
    subdomains: "abcd", maxZoom: 19,
    attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> &copy; <a href="https://carto.com/attributions">CARTO</a>',
  },
  osm: {
    url: "https://tile.osm.org/{z}/{x}/{y}.png", maxZoom: 19,
    attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap contributors</a>',
  },
};
let currentLayer = null;

function setBaseLayer(key) {
  if (!Object.prototype.hasOwnProperty.call(tileSources, key)) key = "google_street";
  if (currentLayer) {
    // Leaflet's remove event detaches this layer's listeners from the map.
    // Calling off() first would leave listeners pointing at a removed layer.
    currentLayer.remove();
    currentLayer.off();
  }
  const {url, ...options} = tileSources[key];
  let errors = 0;
  currentLayer = L.tileLayer(url, {
    ...options,
    keepBuffer: 4,
    updateWhenIdle: false,
    updateWhenZooming: true,
  });
  currentLayer.on("loading", () => { errors = 0; });
  currentLayer.on("tileerror", () => { errors++; $("tile-error").hidden = false; });
  currentLayer.on("load", () => { $("tile-error").hidden = errors === 0; });
  $("tile-error").hidden = true;
  currentLayer.addTo(map);
  map.setMaxZoom(options.maxZoom);
  $("map-layer-select").value = key;
}

function select(id) {
  selected = id;
  render();
  const marker = markers.get(id);
  if (map && marker) {
    // Change only the viewport; station coordinates always come from telemetry.
    map.setView(marker.getLatLng(), Math.max(map.getZoom(), 16), {animate: false});
    marker.openPopup();
  }
}

function popupContent(d) {
  return `<div class="station-popup"><div class="eyebrow">TRẠM QUAN TRẮC</div>
    <h3>${escape(d.name)}</h3>
    <div class="water-row"><span class="water-value">${water(d)}<span class="unit">cm</span></span>${badge(d)}</div>
    <p class="small">${waterNote(d)}</p>
    <div class="popup-meta"><span>${d.gps_valid && !feedFailed ? "GPS hợp lệ" : "Chưa có GPS mới"}</span>
    <span>${d.lat.toFixed(6)}, ${d.lng.toFixed(6)}</span>
    <span>Bản tin: ${time(d.updated_at)}</span></div></div>`;
}

function updateMarkers(devices) {
  if (!map) return;
  const visible = new Set(devices.filter(position).map(d => d.id));
  for (const [id, marker] of markers) {
    if (!visible.has(id)) { marker.remove(); markers.delete(id); }
  }
  for (const d of devices.filter(position)) {
    let marker = markers.get(d.id);
    if (!marker) {
      marker = L.marker([d.lat, d.lng], {
        title: String(d.name), riseOnHover: true, autoPanOnFocus: false,
      }).addTo(map);
      marker.bindPopup(popupContent(d), {
        className: "flood-popup", maxWidth: 280, minWidth: 210,
        // Only an explicit station click may recenter, never popup updates/polling.
        autoPan: false,
      });
      marker.on("click", () => select(d.id));
      markers.set(d.id, marker);
    } else {
      marker.setLatLng([d.lat, d.lng]);
      marker.setPopupContent(popupContent(d));
    }
    marker.setIcon(L.divIcon({
      className: "flood-marker-container",
      iconSize: [64, 66],
      iconAnchor: [32, 58],
      popupAnchor: [0, -60],
      html: `
        <div class="waterdrop-pin ${d.level}${d.gps_valid && !feedFailed ? "" : " stale"}${selected === d.id ? " selected" : ""}">
          <div class="pin-badge">${water(d)}<span class="unit">cm</span></div>
          <div class="pin-shape">
            <div class="pin-inner">
              <svg class="drop-svg" viewBox="0 0 24 24" fill="currentColor">
                <path d="M12 2.6c-2.4 3.9-6 8.5-6 12.4a6 6 0 0 0 12 0c0-3.9-3.6-8.5-6-12.4z"/>
              </svg>
            </div>
          </div>
          <div class="pin-shadow"></div>
        </div>`,
    }));
  }
  $("fit-map").disabled = !markers.size;
  if (!fitted && markers.size) { fitMap(); fitted = true; }
}

function fitMap() {
  if (!map || !markers.size) return;
  const points = [...markers.values()].map(marker => marker.getLatLng());
  if (points.length === 1) {
    map.setView(points[0], 15, {animate: false});
    return;
  }
  map.fitBounds(L.latLngBounds(points), {padding: [60, 60], maxZoom: 16, animate: false});
}

function initMap() {
  try {
    map = L.map("map", {zoomControl: false}).setView([16.1, 107.8], 6);
    L.control.zoom({position: "bottomright"}).addTo(map);
    setBaseLayer(config.defaultLayer);
    $("map-placeholder").hidden = true;
    $("fit-map").disabled = true;
    $("map-layer-select").addEventListener("change", event => setBaseLayer(event.target.value));
    // Layout can resize after data loads as well as when the viewport changes.
    if (typeof ResizeObserver !== "undefined") {
      new ResizeObserver(() => map.invalidateSize()).observe($("map"));
    } else {
      window.addEventListener("resize", () => map.invalidateSize());
    }
  } catch {
    $("map-placeholder").hidden = false;
    $("map-message").textContent = "Không khởi tạo được bản đồ. Hãy tải lại trang hoặc kiểm tra kết nối tới máy chủ.";
    $("fit-map").disabled = true;
    $("map-layer-select").disabled = true;
  }
}
initMap();

let refreshInFlight = null;
function refresh() {
  // Polling and a settings save can request a refresh at the same time.
  if (!refreshInFlight) {
    refreshInFlight = refreshState().finally(() => { refreshInFlight = null; });
  }
  return refreshInFlight;
}

async function refreshState() {
  // AbortSignal.timeout() is missing on older Safari/iOS (< 16), so use AbortController + setTimeout.
  const controller = new AbortController();
  let timedOut = false;
  // Leave room for connection setup and the server's read retry.
  const timer = setTimeout(() => { timedOut = true; controller.abort(); }, 30000);
  try {
    let response, data;
    try {
      response = await fetch("/api/state", {signal:controller.signal});
      data = await response.json();
    } catch (err) {
      if (timedOut) { const e = new Error("timeout"); e.name = "TimeoutError"; throw e; }
      throw err;
    } finally {
      clearTimeout(timer);
    }
    if (!response.ok) throw new Error(data.error || "Không tải được dữ liệu.");
    if (!data || !Array.isArray(data.devices) || !data.devices.every(d =>
      d && typeof d.id === "string" &&
      (d.lat === null || (Number.isFinite(d.lat) && Math.abs(d.lat) <= 90)) &&
      (d.lng === null || (Number.isFinite(d.lng) && Math.abs(d.lng) <= 180)))) {
      throw new Error("Dữ liệu trạm không đúng định dạng.");
    }
    state = data; feedFailed = false;
    if (!state.devices.some(d => d.id === selected)) selected = state.devices[0]?.id ?? null;
    $("connection").textContent = `${data.demo ? "Dữ liệu mẫu" : "Đã đồng bộ"} · ${new Date().toLocaleTimeString("vi-VN")}`;
    $("error").hidden = true; render();
  } catch (error) {
    feedFailed = true; $("error").hidden = false;
    $("error").textContent = `${error.name === "TimeoutError" ? "Kết nối quá thời gian chờ." : error.message} ${state ? "Đang giữ bản dữ liệu cũ." : ""}`;
    $("connection").textContent = "Mất kết nối nguồn dữ liệu";
    if (!state) $("device-list").textContent = "Chưa tải được dữ liệu thiết bị.";
    render();
  }
}
async function poll() {await refresh(); setTimeout(poll, 1500);}
$("search").addEventListener("input", render);
$("fit-map").addEventListener("click", fitMap);
$("settings-button").addEventListener("click", () => {
  for (const [key, value] of Object.entries(userThresholds)) {
    if ($("settings-form").elements[key]) $("settings-form").elements[key].value = value;
  }
  $("settings-message").textContent = "";
  $("settings-dialog").showModal();
});
$("close-settings").addEventListener("click", () => $("settings-dialog").close());
$("settings-form").addEventListener("submit", (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  const values = Object.fromEntries(
    ["watch_cm", "warning_cm", "danger_cm"].map(key => [key, Number(form.elements[key].value)])
  );
  if (!(0 < values.watch_cm && values.watch_cm < values.warning_cm &&
        values.warning_cm < values.danger_cm && values.danger_cm <= 1000)) {
    $("settings-message").textContent = "Cần 0 < theo dõi < cảnh báo < nguy hiểm ≤ 1000 cm.";
    return;
  }
  userThresholds = values;
  try {
    localStorage.setItem("floodwatch_thresholds", JSON.stringify(userThresholds));
  } catch (_) {}
  render();
  $("settings-dialog").close();
});

function toggleSidebar(collapsed) {
  const workspace = document.querySelector(".workspace");
  if (!workspace) return;
  const isCollapsed = collapsed !== undefined ? collapsed : !workspace.classList.contains("sidebar-collapsed");
  workspace.classList.toggle("sidebar-collapsed", isCollapsed);
  if ($("sidebar-open-btn")) $("sidebar-open-btn").hidden = !isCollapsed;
  try {
    localStorage.setItem("floodwatch_sidebar_collapsed", isCollapsed ? "1" : "0");
  } catch (_) {}
  if (map) {
    setTimeout(() => map.invalidateSize({pan: false}), 260);
  }
}

if ($("sidebar-close-btn")) {
  $("sidebar-close-btn").addEventListener("click", () => toggleSidebar(true));
}
if ($("sidebar-open-btn")) {
  $("sidebar-open-btn").addEventListener("click", () => toggleSidebar(false));
}
try {
  if (localStorage.getItem("floodwatch_sidebar_collapsed") === "1") {
    toggleSidebar(true);
  }
} catch (_) {}

poll();
