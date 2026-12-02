#include "web_dashboard.h"
#include <WiFi.h>
#include <WebServer.h>
#include "config.h"
#include "storage.h"
#include "history.h"
#include "wifi_setup.h"

// The stock WebServer serves one connection at a time and waits 5 seconds on
// one that stays silent. Phone browsers open spare silent connections, which
// made the page hang. This keeps silent connections aside and serves
// whichever one has actually sent a request. When all places are taken, the
// connection that has been silent longest is closed to make room, so one
// browser's spare connections can never lock out another device.
class PatientWebServer : public WebServer {
public:
  PatientWebServer(int port) : WebServer(port) {}

  void tick() {
    // Serve every connection whose request has arrived.
    for (Slot &s : _slots) {
      if (!s.used) continue;
      if (s.client.available()) {
        _currentClient = s.client;
        _currentStatus = HC_WAIT_READ;
        _statusChange = millis();
        release(s);
        handleClient(); // answers the request and closes the connection
      } else if (!s.client.connected() || millis() - s.since > IDLE_LIMIT_MS) {
        release(s);
      }
    }

    // Take every new connection, making room if needed.
    for (int i = 0; i < SLOTS; i++) {
      NetworkClient c = _server.accept();
      if (!c) break;
      Slot &s = placeFor();
      s.client = c;
      s.used = true;
      s.since = millis();
    }
  }

private:
  struct Slot {
    NetworkClient client;
    bool used = false;
    unsigned long since = 0;
  };
  static const int SLOTS = 8;
  static const unsigned long IDLE_LIMIT_MS = 5000;
  Slot _slots[SLOTS];

  void release(Slot &s) {
    s.client = NetworkClient();
    s.used = false;
  }

  // A free place, or else the one silent the longest (closed first).
  Slot &placeFor() {
    Slot *oldest = &_slots[0];
    for (Slot &s : _slots) {
      if (!s.used) return s;
      if (s.since < oldest->since) oldest = &s;
    }
    release(*oldest);
    return *oldest;
  }
};

static PatientWebServer server(80);

static Reading s_r;
static bool s_ok = false;

static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>THP Sensor</title>
<style>
  :root { --bg:#f1f1ee; --card:#fcfcfb; --ink:#0b0b0b; --ink2:#52514e; --line:#e1e0dc; --crit:#c62f2f;
          --temp:#eb6834; --hum:#2a78d6; --press:#1baf7a; }
  @media (prefers-color-scheme: dark) {
    :root { --bg:#111110; --card:#1a1a19; --ink:#f0efec; --ink2:#c3c2b7; --line:#34332f; --crit:#f07070;
            --temp:#d95926; --hum:#3987e5; --press:#199e70; color-scheme:dark; }
  }
  * { box-sizing:border-box; }
  body { font-family:system-ui,sans-serif; max-width:460px; margin:0 auto; padding:20px 16px; background:var(--bg); color:var(--ink); }
  h1 { font-size:1.2em; margin:0 0 14px; }
  h2 { font-size:.95em; margin:0 0 8px; }
  .card { background:var(--card); border:1px solid var(--line); border-radius:10px; padding:16px; margin-bottom:14px; }
  .card.alert { border:2px solid var(--crit); }
  #alertMsg { color:var(--crit); font-weight:600; margin:0 0 8px; }
  .row { display:flex; justify-content:space-between; align-items:baseline; padding:7px 0; border-bottom:1px solid var(--line); }
  .row:last-child { border-bottom:0; }
  .row span { color:var(--ink2); }
  .row b { font-size:1.7em; font-weight:600; }
  .row b.small { font-size:1.1em; }
  .muted { color:var(--ink2); font-size:.85em; margin:8px 0 0; }
  .chart { position:relative; margin-bottom:16px; }
  .chart h2 i { display:inline-block; width:12px; height:3px; border-radius:2px; margin-right:7px; vertical-align:middle; }
  .chart svg { display:block; width:100%; height:120px; touch-action:pan-y; }
  .chart text { font-size:10px; fill:var(--ink2); }
  .tip { position:absolute; top:0; right:0; font-size:.85em; color:var(--ink2); }
  label { display:block; margin-top:10px; font-size:.9em; color:var(--ink2); }
  input { width:100%; padding:8px; margin-top:4px; font-size:1em; color:var(--ink); background:var(--bg); border:1px solid var(--line); border-radius:6px; }
  button { margin-top:12px; padding:8px 14px; font-size:.95em; color:var(--ink); background:var(--bg); border:1px solid var(--line); border-radius:6px; cursor:pointer; }
  .net { display:flex; justify-content:space-between; align-items:center; padding:6px 0; border-bottom:1px solid var(--line); }
  .net button { margin:0; padding:4px 10px; }
  .net span { overflow-wrap:anywhere; }
</style></head><body>
<h1 id="name">THP Sensor</h1>

<div class="card" id="readings">
  <p id="alertMsg" hidden>&#9888; Temperature out of range</p>
  <div class="row"><span>Temperature</span><b id="temp">--</b></div>
  <div class="row"><span>Humidity</span><b id="hum">--</b></div>
  <div class="row"><span>Pressure</span><b id="press">--</b></div>
  <div class="row"><span>IP address</span><b class="small" id="ip">--</b></div>
  <p class="muted" id="status">Connecting...</p>
</div>

<div class="card">
  <div class="chart" id="cTemp"></div>
  <div class="chart" id="cHum"></div>
  <div class="chart" id="cPress"></div>
</div>

<div class="card">
  <h2>Temperature alert</h2>
  <form id="limits">
    <label>Min (&deg;C)<input type="number" step="0.1" name="tempMin" required></label>
    <label>Max (&deg;C)<input type="number" step="0.1" name="tempMax" required></label>
    <button>Save limits</button>
    <p class="muted" id="limitsMsg"></p>
  </form>
</div>

<div class="card">
  <h2>Calibrate temperature</h2>
  <form id="cal">
    <label>Actual temperature (&deg;C)<input type="number" step="0.1" min="-40" max="85" name="actual" required></label>
    <button>Calibrate</button> <button type="button" id="calClear">Clear</button>
    <p class="muted" id="calMsg">Let the device run 30 minutes first.</p>
  </form>
  <p class="muted">Correction in use: <span id="offset">--</span></p>
</div>

<div class="card">
  <h2>WiFi networks</h2>
  <div id="nets"></div>
  <form id="addNet">
    <label>Network name (SSID)<input name="ssid" maxlength="32" autocapitalize="off" autocomplete="off" required></label>
    <label>Password<input type="password" name="password" maxlength="63" autocomplete="new-password"></label>
    <button>Add network</button>
    <p class="muted" id="netMsg"></p>
  </form>
  <button id="reset">Forget all and restart</button>
</div>

<script>
const $ = id => document.getElementById(id);
const post = (url, data) => fetch(url, { method:'POST', body:new URLSearchParams(data) });
let limitsLoaded = false;

async function refresh() {
  try {
    const d = await (await fetch('/data')).json();
    const show = (id, v, digits, unit) => $(id).textContent = (d.hasReading && v !== null) ? v.toFixed(digits) + unit : '--';
    show('temp', d.tempC, 1, ' °C');
    show('hum', d.humidity, 0, ' %');
    show('press', d.pressure, 1, ' hPa');
    $('offset').textContent = d.tempOffset.toFixed(1) + ' °C';
    $('ip').textContent = d.ip;
    $('name').textContent = document.title = d.name;
    $('status').textContent = 'Sensor: ' + d.sensor + ' · WiFi: ' + d.wifi + ' (' + d.rssi + ' dBm)';
    $('readings').classList.toggle('alert', d.outOfBound);
    $('alertMsg').hidden = !d.outOfBound;
    if (!limitsLoaded) {
      $('limits').tempMin.value = d.tempMin;
      $('limits').tempMax.value = d.tempMax;
      limitsLoaded = true;
    }
  } catch (e) { $('status').textContent = 'Device not responding'; }
}

// One value over the last 24 hours. The right edge is now.
function chart(el, title, color, unit, digits, minSpan, values, h) {
  const W = el.clientWidth, H = 120, L = 44, R = 8, T = 8, B = 18, DAY = 86400;
  const n = values.length;
  const pts = values.map((v, i) => ({ v, ago: h.ageSec + (n - 1 - i) * h.intervalSec }))
                    .filter(p => p.v !== null && p.ago <= DAY);
  let svg = '';
  if (!pts.length) {
    svg = `<text x="${W / 2}" y="${H / 2}" text-anchor="middle">No data yet</text>`;
  } else {
    let lo = Math.min(...pts.map(p => p.v)), hi = Math.max(...pts.map(p => p.v));
    const pad = Math.max(0, minSpan - (hi - lo)) / 2;
    lo -= pad; hi += pad;
    const x = ago => L + (1 - ago / DAY) * (W - L - R);
    const y = v => T + (hi - v) / (hi - lo) * (H - T - B);
    const clock = ago => new Date(Date.now() - ago * 1000).toLocaleTimeString([], { hour:'2-digit', minute:'2-digit', hour12:false });
    for (const v of [hi, (hi + lo) / 2, lo])
      svg += `<line x1="${L}" x2="${W - R}" y1="${y(v)}" y2="${y(v)}" stroke="var(--line)"/>` +
             `<text x="${L - 6}" y="${y(v) + 3}" text-anchor="end">${v.toFixed(digits)}</text>`;
    for (const hr of [24, 18, 12, 6, 0])
      svg += `<text x="${x(hr * 3600)}" y="${H - 3}" text-anchor="${hr == 24 ? 'start' : hr ? 'middle' : 'end'}">${hr ? clock(hr * 3600) : 'now'}</text>`;
    svg += pts.length > 1
      ? `<polyline fill="none" stroke="${color}" stroke-width="2" stroke-linejoin="round" points="${pts.map(p => x(p.ago) + ',' + y(p.v)).join(' ')}"/>`
      : `<circle cx="${x(pts[0].ago)}" cy="${y(pts[0].v)}" r="4" fill="${color}"/>`;
    svg += `<g class="cross" visibility="hidden"><line y1="${T}" y2="${H - B}" stroke="var(--ink2)"/><circle r="4" fill="${color}" stroke="var(--card)" stroke-width="2"/></g>`;
    el.onpointermove = e => {
      const px = e.clientX - el.getBoundingClientRect().left;
      const p = pts.reduce((a, b) => Math.abs(x(b.ago) - px) < Math.abs(x(a.ago) - px) ? b : a);
      const g = el.querySelector('.cross');
      g.setAttribute('visibility', 'visible');
      g.setAttribute('transform', `translate(${x(p.ago)},0)`);
      g.querySelector('circle').setAttribute('cy', y(p.v));
      el.querySelector('.tip').textContent = clock(p.ago) + '  ' + p.v.toFixed(1) + unit;
    };
    el.onpointerleave = () => {
      el.querySelector('.cross').setAttribute('visibility', 'hidden');
      el.querySelector('.tip').textContent = '';
    };
  }
  el.innerHTML = `<h2><i style="background:${color}"></i>${title}, 24 h</h2><div class="tip"></div>` +
                 `<svg viewBox="0 0 ${W} ${H}" role="img" aria-label="${title}, last 24 hours">${svg}</svg>`;
}

async function refreshHistory() {
  try {
    const h = await (await fetch('/history')).json();
    chart($('cTemp'), 'Temperature', 'var(--temp)', ' °C', 1, 2, h.temp, h);
    chart($('cHum'), 'Humidity', 'var(--hum)', ' %', 0, 10, h.hum, h);
    chart($('cPress'), 'Pressure', 'var(--press)', ' hPa', 1, 4, h.press, h);
  } catch (e) { /* next refresh will try again */ }
}

async function refreshNets() {
  const d = await (await fetch('/wifi')).json();
  $('nets').replaceChildren(...d.saved.map(ssid => {
    const row = document.createElement('div'); row.className = 'net';
    const name = document.createElement('span'); name.textContent = ssid + (ssid === d.current ? ' (connected)' : '');
    const del = document.createElement('button'); del.textContent = 'Forget';
    del.onclick = async () => {
      if (confirm('Forget "' + ssid + '"?')) { await post('/wifi/forget', { ssid }); refreshNets(); }
    };
    row.append(name, del);
    return row;
  }));
  $('netMsg').textContent = d.saved.length + ' of ' + d.max + ' saved on the device' +
    (d.fixed ? ', plus ' + d.fixed + ' in config.h' : '') + '.';
}

$('limits').onsubmit = async e => {
  e.preventDefault();
  const r = await post('/limits', new FormData(e.target));
  $('limitsMsg').textContent = r.ok ? 'Saved.' : await r.text();
  refresh();
};
async function calibrate(data) {
  const r = await post('/calibrate', data);
  $('calMsg').textContent = r.ok ? 'Saved. The new value shows in a few seconds.' : await r.text();
}
$('cal').onsubmit = e => { e.preventDefault(); calibrate(new FormData(e.target)); };
$('calClear').onclick = () => calibrate({});
$('addNet').onsubmit = async e => {
  e.preventDefault();
  const r = await post('/wifi/add', new FormData(e.target));
  if (r.ok) { e.target.reset(); refreshNets(); } else $('netMsg').textContent = await r.text();
};
$('reset').onclick = async () => {
  if (!confirm('Forget all saved networks and restart in setup mode?')) return;
  await post('/wifi/reset', {});
  $('status').textContent = 'Restarting...';
};

refresh(); refreshHistory(); refreshNets().catch(() => {});
setInterval(refresh, 3000);
setInterval(refreshHistory, 300000);
addEventListener('resize', refreshHistory);
</script>
</body></html>
)HTML";

// Quotes a string for JSON (network names can contain anything).
static String jsonString(const String &s) {
  String out = "\"";
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) out += ' ';
    else out += c;
  }
  return out + "\"";
}

static String jsonNumber(float v, int digits) {
  return isnan(v) ? String("null") : String(v, (unsigned int)digits);
}

static void handleRoot() {
  server.send_P(200, "text/html", PAGE);
}

static void handleData() {
  float tMin = storageGetTempMin();
  float tMax = storageGetTempMax();
  bool outOfBound = s_ok && (s_r.tempC < tMin || s_r.tempC > tMax);

  String json;
  json.reserve(320);
  json += "{\"name\":" + jsonString(DEVICE_NAME);
  json += ",\"ip\":\"" + wifiIp() + "\"";
  json += ",\"sensor\":" + jsonString(sensorName());
  json += ",\"wifi\":" + jsonString(WiFi.SSID());
  json += ",\"rssi\":" + String(WiFi.RSSI());
  json += String(",\"hasReading\":") + (s_ok ? "true" : "false");
  json += ",\"tempC\":" + jsonNumber(s_r.tempC, 1);
  json += ",\"humidity\":" + jsonNumber(s_r.humidity, 0);
  json += ",\"pressure\":" + jsonNumber(s_r.pressure, 1);
  json += ",\"tempOffset\":" + jsonNumber(storageGetTempOffset(), 1);
  json += ",\"tempMin\":" + jsonNumber(tMin, 1);
  json += ",\"tempMax\":" + jsonNumber(tMax, 1);
  json += String(",\"outOfBound\":") + (outOfBound ? "true" : "false");
  json += "}";
  server.send(200, "application/json", json);
}

static void handleHistory() {
  server.send(200, "application/json", historyGetJson());
}

static void handleLimits() {
  float tMin = server.arg("tempMin").toFloat();
  float tMax = server.arg("tempMax").toFloat();
  if (!server.hasArg("tempMin") || !server.hasArg("tempMax") || tMin >= tMax) {
    server.send(400, "text/plain", "Min must be lower than max.");
    return;
  }
  storageSetTempMin(tMin);
  storageSetTempMax(tMax);
  server.send(200, "text/plain", "OK");
}

// "actual" = what a trusted thermometer shows now. Without it the correction
// is cleared.
static void handleCalibrate() {
  float offset = 0;
  if (server.hasArg("actual")) {
    if (!s_ok) {
      server.send(400, "text/plain", "No sensor reading to calibrate against.");
      return;
    }
    // s_r already includes the correction in use.
    offset = storageGetTempOffset() + server.arg("actual").toFloat() - s_r.tempC;
    if (fabsf(offset) > 15.0f) {
      server.send(400, "text/plain", "More than 15 degrees apart - check the value.");
      return;
    }
  }
  storageSetTempOffset(offset);
  Reading r;
  s_ok = sensorRead(r); // so that a repeated click starts from the new value
  s_r = r;
  server.send(200, "text/plain", "OK");
}

static void handleWifiList() {
  int fixed = 0;
  for (int i = 0; i < KNOWN_WIFI_NETWORKS_COUNT; i++) {
    if (KNOWN_WIFI_NETWORKS[i].ssid[0] != '\0') fixed++;
  }
  String json = "{\"current\":" + jsonString(WiFi.SSID());
  json += ",\"max\":" + String(WIFI_MAX_SAVED) + ",\"fixed\":" + String(fixed) + ",\"saved\":[";
  for (int i = 0; i < wifiSavedCount(); i++) {
    if (i > 0) json += ",";
    json += jsonString(wifiSavedSsid(i));
  }
  json += "]}"; // passwords are never sent back
  server.send(200, "application/json", json);
}

static void handleWifiAdd() {
  if (wifiSave(server.arg("ssid"), server.arg("password"))) {
    server.send(200, "text/plain", "OK");
  } else if (wifiSavedCount() >= WIFI_MAX_SAVED) {
    server.send(400, "text/plain", "List is full or password too short - forget a network first.");
  } else {
    server.send(400, "text/plain", "Password must be 8-63 characters (empty for an open network).");
  }
}

static void handleWifiForget() {
  wifiForget(server.arg("ssid"));
  server.send(200, "text/plain", "OK");
}

static void handleWifiReset() {
  server.send(200, "text/plain", "Restarting into setup mode...");
  delay(500);
  wifiResetAndRestart();
}

void webserverInit() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/data", HTTP_GET, handleData);
  server.on("/history", HTTP_GET, handleHistory);
  server.on("/limits", HTTP_POST, handleLimits);
  server.on("/calibrate", HTTP_POST, handleCalibrate);
  server.on("/wifi", HTTP_GET, handleWifiList);
  server.on("/wifi/add", HTTP_POST, handleWifiAdd);
  server.on("/wifi/forget", HTTP_POST, handleWifiForget);
  server.on("/wifi/reset", HTTP_POST, handleWifiReset);
  server.begin();
}

void webserverHandle() {
  server.tick();
  delay(1); // lets the WiFi and idle tasks run
}

void webserverUpdateReading(const Reading &r, bool ok) {
  s_r = r;
  s_ok = ok;
}
