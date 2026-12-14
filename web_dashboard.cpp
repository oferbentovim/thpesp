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
  .ranges { display:flex; gap:4px; margin-bottom:14px; }
  .ranges button { flex:1; margin:0; padding:6px 0; font-size:.85em; }
  .ranges button.on { background:var(--ink); color:var(--card); border-color:var(--ink); }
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
  <div class="ranges" id="ranges">
    <button data-r="day">Day</button><button data-r="week">Week</button><button data-r="month">Month</button><button data-r="year">Year</button><button data-r="all">2 years</button>
  </div>
  <div class="chart" id="cTemp"></div>
  <div class="chart" id="cHum"></div>
  <div class="chart" id="cPress"></div>
  <p class="muted" id="histMsg">One reading every 15 minutes, kept for 2 years.</p>
  <button id="csv">Download CSV (all)</button>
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
    $('ip').textContent = d.ip;
    $('name').textContent = document.title = d.name;
    $('status').textContent = 'Sensor: ' + d.sensor + ' · WiFi: ' + d.wifi + ' (' + d.rssi + ' dBm)';
    $('readings').classList.toggle('alert', d.outOfBound);
    $('alertMsg').hidden = !d.outOfBound;
    $('histMsg').textContent = d.clock ? 'One reading every 15 minutes, kept for 2 years.'
                                       : 'History is paused until the clock is set (needs internet).';
    if (!limitsLoaded) {
      $('limits').tempMin.value = d.tempMin;
      $('limits').tempMax.value = d.tempMax;
      limitsLoaded = true;
    }
  } catch (e) { $('status').textContent = 'Device not responding'; }
}

// ---------- History ----------
// The device sends 10-byte records: time, temperature, humidity, pressure.
// Times are UTC; the browser shows them in local time.

const H_START = d => d.setHours(0, 0, 0, 0);
const RANGES = {
  day:   { span: 86400, bucket: 900,
           start: d => { d.setMinutes(0, 0, 0); d.setHours(d.getHours() - d.getHours() % 6); },
           prev: d => d.setHours(d.getHours() - 6),
           text: d => d.toLocaleTimeString([], { hour:'2-digit', minute:'2-digit', hour12:false }),
           tip: { weekday:'short', hour:'2-digit', minute:'2-digit', hour12:false } },
  week:  { span: 7 * 86400, bucket: 3600, centre: true,
           start: H_START, prev: d => d.setDate(d.getDate() - 1),
           text: d => d.toLocaleDateString([], { weekday:'short' }),
           tip: { weekday:'short', hour:'2-digit', minute:'2-digit', hour12:false } },
  month: { span: 30 * 86400, bucket: 3 * 3600,
           start: d => { H_START(d); d.setDate(d.getDate() - (d.getDay() + 6) % 7); },
           prev: d => d.setDate(d.getDate() - 7),
           text: d => d.toLocaleDateString([], { day:'numeric', month:'short' }),
           tip: { day:'numeric', month:'short', hour:'2-digit', minute:'2-digit', hour12:false } },
  year:  { span: 365 * 86400, bucket: 86400, centre: true,
           start: d => { H_START(d); d.setDate(1); }, prev: d => d.setMonth(d.getMonth() - 1),
           text: d => d.toLocaleDateString([], { month:'short' }),
           tip: { day:'numeric', month:'short', year:'numeric' } },
  all:   { span: 730 * 86400, bucket: 2 * 86400,
           start: d => { H_START(d); d.setDate(1); d.setMonth(d.getMonth() - d.getMonth() % 3); },
           prev: d => d.setMonth(d.getMonth() - 3),
           text: d => d.getMonth() ? d.toLocaleDateString([], { month:'short' }) : String(d.getFullYear()),
           tip: { day:'numeric', month:'short', year:'numeric' } },
};
let range = 'week', rows = [], rowsFrom = 0;
try { if (RANGES[localStorage.range]) range = localStorage.range; } catch (e) {}

async function loadHistory(from) {
  const buf = await (await fetch('/history.bin?from=' + from)).arrayBuffer();
  const dv = new DataView(buf), out = [];
  for (let o = 0; o + 10 <= buf.byteLength; o += 10) {
    const v = k => { const x = dv.getInt16(o + k, true); return x === -32768 ? null : x / 10; };
    out.push({ t: dv.getUint32(o, true), v: [v(4), v(6), v(8)] });
  }
  return out.sort((a, b) => a.t - b.t);
}

// Averages one value into buckets of the range's size.
function series(i, from, bucket) {
  const out = [];
  let key = null, sum = 0, n = 0;
  const flush = () => { if (n) out.push({ t: key * bucket + (bucket > 900 ? bucket / 2 : 0), v: sum / n }); };
  for (const r of rows) {
    if (r.t < from || r.v[i] === null) continue;
    const k = Math.floor(r.t / bucket);
    if (k !== key) { flush(); key = k; sum = 0; n = 0; }
    sum += r.v[i]; n++;
  }
  flush();
  return out;
}

function chart(el, title, color, unit, digits, minSpan, idx) {
  const R_ = RANGES[range], W = el.clientWidth, H = 120, L = 44, R = 8, T = 8, B = 18;
  const now = Date.now() / 1000, from = now - R_.span;
  const pts = series(idx, from, R_.bucket);
  let svg = '';
  if (!pts.length) {
    svg = `<text x="${W / 2}" y="${H / 2}" text-anchor="middle">No data for this period yet</text>`;
  } else {
    let lo = Math.min(...pts.map(p => p.v)), hi = Math.max(...pts.map(p => p.v));
    const pad = Math.max(0, minSpan - (hi - lo)) / 2;
    lo -= pad; hi += pad;
    const x = t => L + (t - from) / R_.span * (W - L - R);
    const y = v => T + (hi - v) / (hi - lo) * (H - T - B);
    const when = t => new Date(t * 1000).toLocaleString([], R_.tip);
    for (const v of [hi, (hi + lo) / 2, lo])
      svg += `<line x1="${L}" x2="${W - R}" y1="${y(v)}" y2="${y(v)}" stroke="var(--line)"/>` +
             `<text x="${L - 6}" y="${y(v) + 3}" text-anchor="end">${v.toFixed(digits)}</text>`;
    // Time marks: a faint line at each boundary; the label sits on the line,
    // or in the middle of the period for days of the week and months.
    const d = new Date(now * 1000); R_.start(d);
    for (let next = now; d / 1000 > from - R_.span; next = d / 1000, R_.prev(d)) {
      const t = d / 1000;
      if (t >= from) svg += `<line x1="${x(t)}" x2="${x(t)}" y1="${T}" y2="${H - B}" stroke="var(--line)"/>`;
      let lx = null;
      if (R_.centre) {
        const a = Math.max(t, from);
        if (next - a >= 0.4 * (next - t) && next > a) lx = x((a + next) / 2);
      } else if (t >= from) lx = x(t);
      if (lx !== null && lx > L + 12 && lx < W - R - 12)
        svg += `<text x="${lx}" y="${H - 3}" text-anchor="middle">${R_.text(d)}</text>`;
    }
    // The line, broken where the device was off.
    let path = '';
    pts.forEach((p, i) => {
      const gap = i == 0 || p.t - pts[i - 1].t > 2.5 * R_.bucket;
      const lone = gap && (i == pts.length - 1 || pts[i + 1].t - p.t > 2.5 * R_.bucket);
      path += (gap ? 'M' : 'L') + x(p.t).toFixed(1) + ',' + y(p.v).toFixed(1) + (lone ? 'l0,0' : '');
    });
    svg += `<path d="${path}" fill="none" stroke="${color}" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"/>`;
    svg += `<g class="cross" visibility="hidden"><line y1="${T}" y2="${H - B}" stroke="var(--ink2)"/><circle r="4" fill="${color}" stroke="var(--card)" stroke-width="2"/></g>`;
    el.onpointermove = e => {
      const px = e.clientX - el.getBoundingClientRect().left;
      const p = pts.reduce((a, b) => Math.abs(x(b.t) - px) < Math.abs(x(a.t) - px) ? b : a);
      const g = el.querySelector('.cross');
      g.setAttribute('visibility', 'visible');
      g.setAttribute('transform', `translate(${x(p.t)},0)`);
      g.querySelector('circle').setAttribute('cy', y(p.v));
      el.querySelector('.tip').textContent = when(p.t) + '  ' + p.v.toFixed(1) + unit;
    };
    el.onpointerleave = () => {
      el.querySelector('.cross').setAttribute('visibility', 'hidden');
      el.querySelector('.tip').textContent = '';
    };
  }
  el.innerHTML = `<h2><i style="background:${color}"></i>${title}</h2><div class="tip"></div>` +
                 `<svg viewBox="0 0 ${W} ${H}" role="img" aria-label="${title} history">${svg}</svg>`;
}

function drawCharts() {
  for (const b of $('ranges').children) b.classList.toggle('on', b.dataset.r === range);
  chart($('cTemp'), 'Temperature', 'var(--temp)', ' °C', 1, 2, 0);
  chart($('cHum'), 'Humidity', 'var(--hum)', ' %', 0, 10, 1);
  chart($('cPress'), 'Pressure', 'var(--press)', ' hPa', 1, 4, 2);
}

async function refreshHistory() {
  try {
    rowsFrom = Math.floor(Date.now() / 1000 - RANGES[range].span);
    rows = await loadHistory(rowsFrom);
  } catch (e) { /* next refresh will try again */ }
  drawCharts();
}

$('ranges').onclick = e => {
  if (!e.target.dataset.r) return;
  range = e.target.dataset.r;
  try { localStorage.range = range; } catch (err) {}
  drawCharts();      // at once with what is loaded, then with the full period
  refreshHistory();
};

$('csv').onclick = async () => {
  const btn = $('csv');
  btn.disabled = true; btn.textContent = 'Preparing...';
  try {
    const all = await loadHistory(0);
    const two = n => String(n).padStart(2, '0');
    const cell = v => v === null ? '' : v.toFixed(1);
    let csv = 'Time,Temperature (C),Humidity (%),Pressure (hPa)\r\n';
    for (const r of all) {
      const d = new Date(r.t * 1000);
      csv += `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())} ${two(d.getHours())}:${two(d.getMinutes())},` +
             `${cell(r.v[0])},${cell(r.v[1])},${cell(r.v[2])}\r\n`;
    }
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([csv], { type:'text/csv' }));
    a.download = $('name').textContent + '-history.csv';
    a.click();
    URL.revokeObjectURL(a.href);
  } catch (e) { alert('Download failed - try again.'); }
  btn.disabled = false; btn.textContent = 'Download CSV (all)';
};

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
addEventListener('resize', drawCharts);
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
  json += ",\"tempMin\":" + jsonNumber(tMin, 1);
  json += ",\"tempMax\":" + jsonNumber(tMax, 1);
  json += String(",\"outOfBound\":") + (outOfBound ? "true" : "false");
  json += String(",\"clock\":") + (historyClockSet() ? "true" : "false");
  json += "}";
  server.send(200, "application/json", json);
}

static void sendPart(const uint8_t *data, size_t len) {
  server.sendContent((const char *)data, len);
}

// /history.bin?from=<unix time>: the stored readings, see history.h.
static void handleHistory() {
  uint32_t from = strtoul(server.arg("from").c_str(), nullptr, 10);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(historyBytes(from));
  server.send(200, "application/octet-stream", "");
  historyStream(from, sendPart);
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
  server.on("/history.bin", HTTP_GET, handleHistory);
  server.on("/limits", HTTP_POST, handleLimits);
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
