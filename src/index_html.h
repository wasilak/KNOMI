// '$' is the template placeholder character (TEMPLATE_PLACEHOLDER): do not
// use it anywhere in this page except around placeholder names.
const char index_html[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>KNOMI</title>
<link rel="shortcut icon" type="image/x-icon" href="/favicon.ico">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#1a1030">
<style>
:root {
  --bg: #0e0a18;
  --card: #18122a;
  --card2: #211938;
  --line: #31264f;
  --text: #ece8f6;
  --muted: #9d93b8;
  --accent: #a78bfa;
  --accent2: #d946ef;
  --ok: #4ade80;
  --warn: #fbbf24;
  --bad: #f87171;
  --grad: linear-gradient(135deg, #7c3aed 0%, #c026d3 100%);
}
* { box-sizing: border-box; }
body {
  margin: 0;
  font-family: system-ui, -apple-system, "Segoe UI", Roboto, sans-serif;
  color: var(--text);
  background: var(--bg);
  background-image:
    radial-gradient(60rem 30rem at 10% -10%, rgba(124,58,237,.28), transparent 60%),
    radial-gradient(50rem 30rem at 110% 10%, rgba(192,38,211,.18), transparent 60%);
  background-attachment: fixed;
  min-height: 100vh;
}
header { padding: 22px 20px 18px; text-align: center; }
header h1 {
  margin: 0;
  font-size: 1.9rem;
  letter-spacing: .18em;
  font-weight: 800;
  background: var(--grad);
  -webkit-background-clip: text;
  background-clip: text;
  color: transparent;
}
header .sub { color: var(--muted); font-size: .85rem; margin-top: 4px; }
main { max-width: 920px; margin: 0 auto; padding: 0 14px 40px; display: grid; gap: 16px; }
.card {
  background: linear-gradient(180deg, var(--card2), var(--card));
  border: 1px solid var(--line);
  border-radius: 16px;
  padding: 18px;
  box-shadow: 0 10px 30px rgba(0,0,0,.35);
}
.card h2 {
  margin: 0 0 14px;
  font-size: .8rem;
  font-weight: 700;
  letter-spacing: .14em;
  text-transform: uppercase;
  color: var(--accent);
}
.hint { color: var(--muted); font-size: .8rem; margin: 6px 0 0; }
.status-head { display: flex; align-items: center; justify-content: space-between; gap: 10px; flex-wrap: wrap; }
.printer-name { font-size: 1.3rem; font-weight: 700; }
.pill {
  display: inline-flex; align-items: center; gap: 6px;
  padding: 4px 12px; border-radius: 999px;
  font-size: .8rem; font-weight: 600;
  background: #2a2140; color: var(--muted);
}
.pill::before { content: ""; width: 8px; height: 8px; border-radius: 50%; background: currentColor; }
.pill.ok { color: var(--ok); }
.pill.run { color: var(--accent2); }
.pill.warn { color: var(--warn); }
.pill.bad { color: var(--bad); }
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(150px, 1fr)); gap: 12px; margin-top: 14px; }
.tile { background: rgba(0,0,0,.22); border: 1px solid var(--line); border-radius: 12px; padding: 12px 14px; }
.tile .k { color: var(--muted); font-size: .75rem; text-transform: uppercase; letter-spacing: .1em; }
.tile .v { font-size: 1.5rem; font-weight: 700; margin-top: 4px; font-variant-numeric: tabular-nums; }
.tile .v small { font-size: .85rem; color: var(--muted); font-weight: 500; }
.bar { height: 6px; border-radius: 3px; background: #2a2140; margin-top: 8px; overflow: hidden; }
.bar > i { display: block; height: 100%; width: 0; background: var(--grad); transition: width .6s; }
.progress { margin-top: 14px; }
.progress .row { display: flex; justify-content: space-between; color: var(--muted); font-size: .85rem; gap: 10px; }
.progress .row b { color: var(--text); }
.progress .bar { height: 10px; border-radius: 5px; }
.progress .eta { margin-top: 8px; color: var(--accent); font-weight: 600; }
#st-file { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
input[type=text], input[type=password], select {
  width: 100%;
  padding: 10px 12px;
  color: var(--text);
  background: #120d20;
  border: 1px solid var(--line);
  border-radius: 10px;
  font-size: .95rem;
  outline: none;
  transition: border-color .2s, box-shadow .2s;
}
input[type=text]:focus, input[type=password]:focus, select:focus {
  border-color: var(--accent);
  box-shadow: 0 0 0 3px rgba(167,139,250,.25);
}
input::placeholder { color: #6b6187; }
input[type=radio], input[type=checkbox] { accent-color: #a855f7; width: 20px; height: 20px; }
input[type=color] { width: 56px; height: 36px; border: 1px solid var(--line); border-radius: 8px; background: none; padding: 2px; }
.printer-row, .printer-cols {
  display: grid;
  grid-template-columns: 28px 1.1fr 1.6fr .7fr .8fr;
  gap: 8px; align-items: center;
}
.printer-row { padding: 8px; border-radius: 12px; transition: background .2s; }
.printer-row:has(input[type=radio]:checked) { background: rgba(167,139,250,.12); }
.printer-cols { padding: 0 8px 4px; color: var(--muted); font-size: .72rem; text-transform: uppercase; letter-spacing: .08em; }
@media (max-width: 640px) {
  .printer-cols { display: none; }
  .printer-row { grid-template-columns: 28px 1fr 1fr; }
  .printer-row input[type=radio] { grid-row: span 2; }
}
.field { display: grid; grid-template-columns: 200px 1fr; gap: 6px 14px; align-items: center; padding: 8px 0; border-bottom: 1px solid rgba(49,38,79,.6); }
.field:last-of-type { border-bottom: none; }
.field > span:first-child { color: var(--muted); font-size: .9rem; }
.field .hint { grid-column: 2; margin: 0; }
@media (max-width: 640px) {
  .field { grid-template-columns: 1fr; }
  .field .hint { grid-column: 1; }
}
.actions { display: flex; flex-wrap: wrap; gap: 10px; margin-top: 14px; justify-content: flex-end; }
.btn {
  border: none; cursor: pointer;
  padding: 11px 20px; border-radius: 10px;
  font-size: .95rem; font-weight: 600;
  color: #fff; background: var(--grad);
  box-shadow: 0 6px 18px rgba(124,58,237,.35);
  transition: transform .1s, filter .2s;
  text-decoration: none; display: inline-block;
}
.btn:hover { filter: brightness(1.12); }
.btn:active { transform: translateY(1px); }
.btn.ghost { background: transparent; border: 1px solid var(--line); color: var(--text); box-shadow: none; }
.btn.ghost:hover { border-color: var(--accent); }
.btn.danger { background: linear-gradient(135deg, #be123c, #db2777); box-shadow: 0 6px 18px rgba(190,18,60,.3); }
.table-wrap { max-height: 16em; overflow-y: auto; border: 1px solid var(--line); border-radius: 12px; }
table { width: 100%; border-collapse: collapse; }
th { position: sticky; top: 0; background: #2a1f48; color: var(--accent); font-size: .75rem; text-transform: uppercase; letter-spacing: .1em; padding: 10px; text-align: left; }
td { padding: 10px; border-top: 1px solid var(--line); }
tr.showpop { cursor: pointer; transition: background .15s; }
tr.showpop:hover { background: rgba(167,139,250,.1); }
tr.showpop td:last-child { color: var(--ok); font-weight: 600; }
.info { display: grid; grid-template-columns: max-content 1fr; gap: 6px 16px; font-size: .9rem; margin: 0; }
.info dt { color: var(--muted); }
.info dd { margin: 0; font-variant-numeric: tabular-nums; word-break: break-all; }
.grid2 { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 16px; }
.modal, #popup_id {
  display: none; position: fixed; inset: 0; z-index: 10;
  background: rgba(8,5,16,.7);
  backdrop-filter: blur(4px);
  padding: 20px;
}
.dialog {
  max-width: 420px; margin: 12vh auto 0;
  background: var(--card2); border: 1px solid var(--line);
  border-radius: 16px; padding: 20px;
  box-shadow: 0 20px 60px rgba(0,0,0,.5);
}
.dialog h3 { margin: 0 0 12px; color: var(--accent); }
.dialog .close { float: right; color: var(--muted); font-size: 26px; line-height: 20px; cursor: pointer; }
.dialog .close:hover { color: var(--text); }
.dialog form > * { margin-bottom: 10px; }
.kv { display: grid; grid-template-columns: max-content 1fr; gap: 6px 14px; font-size: .95rem; margin: 0; }
.kv dt { color: var(--muted); }
.kv dd { margin: 0; color: var(--accent); font-weight: 600; word-break: break-all; }
footer { text-align: center; color: #5d5378; font-size: .75rem; padding-bottom: 24px; }
</style>
</head>
<body>
<header>
  <h1>KNOMI</h1>
  <div class="sub">Settings &amp; live status</div>
</header>
<main>

  <section class="card" id="status">
    <div class="status-head">
      <div class="printer-name" id="st-name">&hellip;</div>
      <span class="pill" id="st-state">connecting</span>
    </div>
    <div class="tiles">
      <div class="tile">
        <div class="k">Nozzle</div>
        <div class="v"><span id="st-noz">--</span>&deg; <small id="st-noz-t"></small></div>
        <div class="bar"><i id="st-noz-b"></i></div>
      </div>
      <div class="tile">
        <div class="k">Bed</div>
        <div class="v"><span id="st-bed">--</span>&deg; <small id="st-bed-t"></small></div>
        <div class="bar"><i id="st-bed-b"></i></div>
      </div>
      <div class="tile">
        <div class="k">Layer</div>
        <div class="v" id="st-layer">--</div>
      </div>
      <div class="tile">
        <div class="k">Print time</div>
        <div class="v" id="st-time">--</div>
      </div>
    </div>
    <div class="progress" id="st-progress" hidden>
      <div class="row"><span id="st-file"></span><b id="st-pct">0%</b></div>
      <div class="bar"><i id="st-pct-b"></i></div>
      <div class="row eta"><span id="st-left"></span><span id="st-done"></span></div>
    </div>
  </section>

  <section class="card">
    <h2>Printers</h2>
    <form id="klipper-form" name="klipper-form" action="/" method="POST">
      <div class="printer-cols"><span></span><span>Name</span><span>Moonraker host</span><span>Port</span><span>Tool</span></div>
      <label class="printer-row">
        <input type="radio" id="printer0_active" name="active_printer" value="0" $printer0_active$>
        <input type="text" id="printer0_name" name="printer0_name" $printer0_name$ maxlength="15" placeholder="name">
        <input type="text" id="printer0_ip" name="printer0_ip" $printer0_ip$ maxlength="64" placeholder="1.2.3.4 or printer.local">
        <input type="text" id="printer0_port" name="printer0_port" $printer0_port$ maxlength="5" placeholder="port">
        <input type="text" id="printer0_tool" name="printer0_tool" $printer0_tool$ maxlength="6" placeholder="tool0">
      </label>
      <label class="printer-row">
        <input type="radio" id="printer1_active" name="active_printer" value="1" $printer1_active$>
        <input type="text" id="printer1_name" name="printer1_name" $printer1_name$ maxlength="15" placeholder="name">
        <input type="text" id="printer1_ip" name="printer1_ip" $printer1_ip$ maxlength="64" placeholder="1.2.3.4 or printer.local">
        <input type="text" id="printer1_port" name="printer1_port" $printer1_port$ maxlength="5" placeholder="port">
        <input type="text" id="printer1_tool" name="printer1_tool" $printer1_tool$ maxlength="6" placeholder="tool0">
      </label>
      <label class="printer-row">
        <input type="radio" id="printer2_active" name="active_printer" value="2" $printer2_active$>
        <input type="text" id="printer2_name" name="printer2_name" $printer2_name$ maxlength="15" placeholder="name">
        <input type="text" id="printer2_ip" name="printer2_ip" $printer2_ip$ maxlength="64" placeholder="1.2.3.4 or printer.local">
        <input type="text" id="printer2_port" name="printer2_port" $printer2_port$ maxlength="5" placeholder="port">
        <input type="text" id="printer2_tool" name="printer2_tool" $printer2_tool$ maxlength="6" placeholder="tool0">
      </label>
      <label class="printer-row">
        <input type="radio" id="printer3_active" name="active_printer" value="3" $printer3_active$>
        <input type="text" id="printer3_name" name="printer3_name" $printer3_name$ maxlength="15" placeholder="name">
        <input type="text" id="printer3_ip" name="printer3_ip" $printer3_ip$ maxlength="64" placeholder="1.2.3.4 or printer.local">
        <input type="text" id="printer3_port" name="printer3_port" $printer3_port$ maxlength="5" placeholder="port">
        <input type="text" id="printer3_tool" name="printer3_tool" $printer3_tool$ maxlength="6" placeholder="tool0">
      </label>
    </form>
    <p class="hint">Pick the printer this screen follows. Up to 4 printers can be saved.</p>
    <div class="actions">
      <button class="btn" type="button" onclick="showPopupKlipper()">Save printers</button>
    </div>
  </section>

  <section class="card">
    <h2>Wi-Fi networks</h2>
    <div class="table-wrap">
      <table>
        <thead><tr><th>SSID</th><th>RSSI</th><th>Status</th></tr></thead>
        <tbody>
          $wifi_list$
        </tbody>
      </table>
    </div>
    <p class="hint">Tap a network to connect KNOMI to it.</p>
    <form name="refresh" action="/" method="POST" class="actions">
      <input type="hidden" name="refresh" value="1">
      <button class="btn ghost" type="submit">Scan again</button>
    </form>
  </section>

  <section class="card">
    <h2>Device</h2>
    <form id="knomi-form" name="knomi-form" action="/" method="POST">
      <label class="field">
        <span>Wi-Fi mode</span>
        <select id="mode" name="mode">
          <option value="ap" $ap$>AP</option>
          <option value="sta" $sta$>STA</option>
          <option value="apsta" $apsta$>AP+STA</option>
        </select>
      </label>
      <label class="field">
        <span>AP SSID</span>
        <input type="text" id="ap-ssid" name="ap_ssid" $ap_ssid$ minlength="1" maxlength="32" required>
      </label>
      <label class="field">
        <span>AP password</span>
        <input type="text" id="ap-pwd" name="ap_password" $ap_password$ minlength="8" maxlength="64" placeholder="empty = open AP, else 8+ chars">
      </label>
      <label class="field">
        <span>Hostname</span>
        <input type="text" id="hostname" name="hostname" $hostname$ maxlength="15">
      </label>
      <label class="field">
        <span>Web UI password</span>
        <input type="password" id="web-password" name="web_password" maxlength="64" placeholder="$web_password_status$">
        <p class="hint">Login name is always "admin". The browser asks for it once a password is set.</p>
      </label>
      <label class="field">
        <span>Screensaver</span>
        <input type="checkbox" id="screensaver" name="screensaver" $screensaver_checked$>
        <p class="hint">Off: show live temperatures instead of the idle animation.</p>
      </label>
      <label class="field">
        <span>UTC offset (hours)</span>
        <input type="text" id="tz_offset" name="tz_offset" $tz_offset$ maxlength="6" placeholder="e.g. 1 or -5 or 5.5">
        <p class="hint">Used for the estimated finish time on the print screen.</p>
      </label>
      <label class="field">
        <span>Timezone rule (POSIX)</span>
        <input type="text" id="tz_posix" name="tz_posix" $tz_posix$ maxlength="47" placeholder="e.g. CET-1CEST,M3.5.0,M10.5.0/3">
        <p class="hint">Optional. Switches summer and winter time by itself and overrides the UTC offset.</p>
      </label>
      <label class="field">
        <span>Screen theme color</span>
        <input type="color" id="theme_color" name="theme_color" $theme_color_hex$>
      </label>
    </form>
    <div class="actions">
      <button class="btn" type="button" onclick="showPopupKnomi()">Save device settings</button>
    </div>
  </section>

  <div class="grid2">
    <section class="card">
      <h2>About</h2>
      <dl class="info">
        <dt>STA IP</dt><dd>$info_sta_ip$</dd>
        <dt>AP IP</dt><dd>$info_ap_ip$</dd>
        <dt>mDNS</dt><dd>$info_local$</dd>
        <dt>Moonraker</dt><dd>$info_host$</dd>
        <dt>Firmware</dt><dd>$info_fw_version$</dd>
        <dt>Heap</dt><dd id="st-heap">$info_heap$</dd>
        <dt>Wi-Fi signal</dt><dd id="st-rssi">--</dd>
        <dt>Uptime</dt><dd id="st-up">--</dd>
      </dl>
    </section>
    <section class="card">
      <h2>Maintenance</h2>
      <p class="hint">The backup holds Wi-Fi and printer passwords in plain text. Keep it private.</p>
      <div class="actions" style="justify-content:flex-start">
        <a class="btn ghost" href="/config/export">Download backup</a>
        <button class="btn ghost" type="button" onclick="document.getElementById('config-import-file').click()">Restore backup</button>
        <input type="file" id="config-import-file" accept=".json" hidden onchange="importConfig(this)">
      </div>
      <div class="actions" style="justify-content:flex-start">
        <a class="btn" href="update">Update firmware</a>
        <button class="btn danger" type="button" onclick="showPopupRestart()">Restart</button>
      </div>
      <form id="restart-form" name="restart-form" action="/" method="POST">
        <input type="hidden" name="restart">
      </form>
    </section>
  </div>
</main>
<footer>KNOMI custom firmware</footer>

<div id="modalOne" class="modal">
  <div class="dialog">
    <span class="close">&times;</span>
    <h3>Connect to Wi-Fi</h3>
    <form action="/" method="POST">
      <input readonly id="ssid" type="text" name="ssid" placeholder="ssid">
      <input type="password" name="password" placeholder="password">
      <div class="actions"><button class="btn" type="submit">Connect</button></div>
    </form>
  </div>
</div>

<div id="popup_id">
  <div class="dialog">
    <h3 id="popup_title_id"></h3>
    <div id="popup_content_id"></div>
    <div class="actions">
      <button class="btn ghost" type="button" onclick="popupAnswer(false)">Cancel</button>
      <button class="btn" type="button" onclick="popupAnswer(true)">Confirm</button>
    </div>
  </div>
</div>

<script>
var popupResolve = null;
function el(id) { return document.getElementById(id); }
function val(id) { return el(id).value; }
// builds the confirm dialog with textContent, so field values are never parsed as HTML
function askConfirm(title, rows, text) {
  el("popup_title_id").textContent = title;
  var box = el("popup_content_id");
  box.textContent = "";
  if (rows) {
    var dl = document.createElement("dl");
    dl.className = "kv";
    rows.forEach(function (r) {
      var dt = document.createElement("dt"); dt.textContent = r[0];
      var dd = document.createElement("dd"); dd.textContent = r[1] || "(empty)";
      dl.appendChild(dt); dl.appendChild(dd);
    });
    box.appendChild(dl);
  }
  if (text) { var p = document.createElement("p"); p.textContent = text; box.appendChild(p); }
  el("popup_id").style.display = "block";
  return new Promise(function (resolve) { popupResolve = resolve; });
}
function popupAnswer(ok) {
  el("popup_id").style.display = "none";
  if (popupResolve) { popupResolve(ok); popupResolve = null; }
}
async function showPopupKlipper() {
  var active = document.querySelector('input[name="active_printer"]:checked');
  var i = active ? active.value : "0";
  var ok = await askConfirm("Save printers", [
    ["Active printer", val("printer" + i + "_name") || ("#" + i)],
    ["Moonraker host", val("printer" + i + "_ip")],
    ["Port", val("printer" + i + "_port")],
    ["Tool", val("printer" + i + "_tool")]]);
  if (ok) el("klipper-form").submit();
}
async function showPopupKnomi() {
  var m = el("mode");
  var ok = await askConfirm("Save device settings", [
    ["Wi-Fi mode", m.options[m.selectedIndex].text],
    ["AP SSID", val("ap-ssid")],
    ["AP password", val("ap-pwd")],
    ["Hostname", val("hostname")]]);
  if (ok) el("knomi-form").submit();
}
async function showPopupRestart() {
  var ok = await askConfirm("Restart KNOMI?", null,
    "KNOMI drops the network connection and restarts. Reload this page after it is back.");
  if (ok) el("restart-form").submit();
}
// the device expects the JSON file as the raw request body
function importConfig(input) {
  var file = input.files[0];
  if (!file) return;
  fetch("/config/import", {method: "POST", headers: {"Content-Type": "application/json"}, body: file})
    .then(function (r) { return r.text().then(function (t) { alert((r.ok ? "" : "Import failed: ") + t.replace(/<[^>]*>/g, " ")); }); })
    .catch(function (e) { alert("Import failed: " + e); });
  input.value = "";
}

document.querySelectorAll(".showpop").forEach(function (row) {
  row.onclick = function () {
    el(row.getAttribute("data-modal")).style.display = "block";
    el("ssid").value = row.querySelector(".ssid").textContent;
  };
});
document.querySelectorAll(".modal .close").forEach(function (btn) {
  btn.onclick = function () { btn.closest(".modal").style.display = "none"; };
});
window.addEventListener("click", function (e) {
  if (e.target.classList && e.target.classList.contains("modal")) e.target.style.display = "none";
});

// live status from /api/status
function hms(s) {
  var h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60);
  return h ? h + "h " + (m < 10 ? "0" : "") + m + "m" : m + "m " + (s % 60) + "s";
}
function temp(id, cur, tgt, max) {
  el(id).textContent = cur;
  el(id + "-t").textContent = tgt > 0 ? "/ " + tgt + "°" : "";
  el(id + "-b").style.width = Math.min(100, Math.max(0, cur / max * 100)) + "%";
}
function setState(text, cls) {
  var s = el("st-state");
  s.textContent = text;
  s.className = "pill " + cls;
}
function poll() {
  fetch("/api/status", {cache: "no-store"})
    .then(function (r) { if (!r.ok) throw r.status; return r.json(); })
    .then(function (d) {
      el("st-name").textContent = d.printer || "Printer";
      if (!d.connected) setState("Moonraker offline", "bad");
      else if (!d.ready) setState("Klipper not ready", "warn");
      else if (d.paused) setState("Paused", "warn");
      else if (d.printing) setState("Printing", "run");
      else setState("Ready", "ok");
      temp("st-noz", d.nozzle, d.nozzle_target, 300);
      temp("st-bed", d.bed, d.bed_target, 120);
      el("st-layer").textContent = d.printing && d.layer >= 0 && d.layers > 0 ? d.layer + " / " + d.layers : "--";
      el("st-time").textContent = d.printing ? hms(d.duration) : "--";
      el("st-progress").hidden = !d.printing;
      el("st-file").textContent = d.file;
      el("st-file").title = d.file;
      el("st-pct").textContent = d.progress + "%";
      el("st-pct-b").style.width = d.progress + "%";
      el("st-left").textContent = d.left ? hms(d.left) + " left" : "";
      el("st-done").textContent = d.finish_in ? "Done " +
        new Date(Date.now() + d.finish_in * 1000).toLocaleTimeString([], {hour: "2-digit", minute: "2-digit"}) : "";
      el("st-rssi").textContent = d.rssi ? d.rssi + " dBm" : "--";
      el("st-up").textContent = hms(d.uptime);
      el("st-heap").textContent = d.heap_kb + " KB free";
    })
    .catch(function () { setState("KNOMI unreachable", "bad"); })
    .finally(function () { setTimeout(poll, document.hidden ? 15000 : 3000); });
}
poll();
</script>
</body>
</html>)rawliteral";
