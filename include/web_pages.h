#pragma once

// Shared visual style used by all pages.
static const char PAGE_STYLE[] PROGMEM = R"rawliteral(
<style>
  :root{color-scheme:light dark;--bg:#f4f5f7;--card:#ffffff;--text:#1b1e23;--muted:#6b7280;
        --accent:#2563eb;--good:#16a34a;--bad:#dc2626;--border:#e5e7eb;}
  @media(prefers-color-scheme:dark){
    :root{--bg:#14161a;--card:#1f2229;--text:#f2f3f5;--muted:#9aa0aa;--border:#2c303a;}
  }
  *{box-sizing:border-box;}
  body{margin:0;font-family:-apple-system,Segoe UI,Roboto,Helvetica,Arial,sans-serif;
       background:var(--bg);color:var(--text);padding:24px 16px 60px;}
  .wrap{max-width:640px;margin:0 auto;}
  h1{font-size:1.4rem;margin:0 0 4px;}
  .sub{color:var(--muted);font-size:.85rem;margin-bottom:20px;}
  nav{display:flex;gap:10px;margin-bottom:20px;flex-wrap:wrap;}
  nav a{color:var(--accent);text-decoration:none;font-size:.9rem;font-weight:600;}
  nav a:hover{text-decoration:underline;}
  .card{background:var(--card);border:1px solid var(--border);border-radius:12px;
        padding:18px 20px;margin-bottom:16px;}
  .row{display:flex;justify-content:space-between;align-items:center;padding:8px 0;
       border-bottom:1px solid var(--border);font-size:.92rem;}
  .row:last-child{border-bottom:none;}
  .row .label{color:var(--muted);}
  .row .val{font-weight:600;}
  .dot{display:inline-block;width:12px;height:12px;border-radius:50%;margin-right:8px;
       background:var(--muted);}
  .dot.on{background:var(--good);box-shadow:0 0 8px var(--good);}
  .status-line{display:flex;align-items:center;font-size:1.1rem;font-weight:700;margin-bottom:4px;}
  .pill{display:inline-block;padding:2px 9px;border-radius:20px;font-size:.75rem;font-weight:700;}
  .pill.good{background:rgba(22,163,74,.15);color:var(--good);}
  .pill.bad{background:rgba(220,38,38,.15);color:var(--bad);}
  label{display:block;font-size:.82rem;color:var(--muted);margin:14px 0 5px;}
  input[type=text],input[type=password],input[type=number]{
    width:100%;padding:10px 12px;border-radius:8px;border:1px solid var(--border);
    background:var(--bg);color:var(--text);font-size:.95rem;}
  input[type=file]{width:100%;}
  input[type=range]{width:100%;margin-top:6px;accent-color:var(--accent);}
  .scale{display:flex;justify-content:space-between;color:var(--muted);font-size:.75rem;}
  .big{font-size:1.05rem;font-weight:700;color:var(--text);}
  .grid3{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;}
  .grid3 label{margin-top:8px;}
  button,.btn{cursor:pointer;border:none;border-radius:8px;padding:10px 16px;
      font-size:.9rem;font-weight:600;background:var(--accent);color:#fff;margin-top:16px;}
  button.secondary{background:transparent;color:var(--accent);border:1px solid var(--accent);}
  button.danger{background:transparent;color:var(--bad);border:1px solid var(--bad);}
  .actions{display:flex;gap:10px;flex-wrap:wrap;}
  .hint{color:var(--muted);font-size:.78rem;margin-top:4px;}
  .toast{position:fixed;bottom:20px;left:50%;transform:translateX(-50%);
      background:var(--card);border:1px solid var(--border);padding:10px 18px;
      border-radius:8px;font-size:.85rem;opacity:0;transition:opacity .3s;pointer-events:none;}
  .toast.show{opacity:1;}
  progress{width:100%;height:14px;border-radius:8px;margin-top:14px;}
</style>
)rawliteral";

// ---------------------------------------------------------------------------
static const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Motion Sensor</title>
%STYLE%
</head><body><div class="wrap">
  <h1 id="title">Motion Sensor</h1>
  <div class="sub">Firmware <span id="fw">-</span> &middot; <span id="devname">-</span></div>
  <nav><a href="/">Dashboard</a><a href="/settings">Settings</a><a href="/update">Firmware Update</a></nav>

  <div class="card">
    <div class="status-line"><span id="dot" class="dot"></span><span id="motionText">Unknown</span></div>
    <div class="hint" id="lastMotion">-</div>
  </div>

  <div class="card">
    <div class="row"><span class="label">Motion events (today)</span><span class="val" id="countToday">-</span></div>
    <div class="row"><span class="label">Motion events (total)</span><span class="val" id="count">-</span></div>
    <div class="row"><span class="label">Filtered false triggers (today / total)</span><span class="val" id="filtered">-</span></div>
    <div class="row"><span class="label">Sensitivity</span><span class="val"><a id="sens" href="/settings#sensitivity" style="color:var(--accent);text-decoration:none;">-</a></span></div>
    <div class="row"><span class="label">PIR output (raw)</span><span class="val" id="pirRaw">-</span></div>
    <div class="row"><span class="label">Uptime</span><span class="val" id="uptime">-</span></div>
    <div class="row"><span class="label">Wi-Fi signal</span><span class="val" id="rssi">-</span></div>
    <div class="row"><span class="label">IP address</span><span class="val" id="ip">-</span></div>
    <div class="row"><span class="label">Free heap</span><span class="val" id="heap">-</span></div>
    <div class="row"><span class="label">MQTT / Home Assistant</span>
      <span class="val" id="mqtt"><span class="pill" id="mqttPill">-</span></span></div>
  </div>

  <div class="card">
    <div class="sub" style="margin-bottom:10px;">Recent motion</div>
    <ul id="historyList" style="list-style:none;margin:0;padding:0;font-size:.88rem;"></ul>
  </div>
</div>

<script>
function fmtAgo(ms){
  if(ms<0) return "never";
  let s=Math.floor(ms/1000);
  if(s<5) return "just now";
  if(s<60) return s+"s ago";
  let m=Math.floor(s/60); if(m<60) return m+"m "+ (s%60)+"s ago";
  let h=Math.floor(m/60); return h+"h "+(m%60)+"m ago";
}
function fmtDur(ms){
  let s=Math.floor(ms/1000);
  let d=Math.floor(s/86400); s%=86400;
  let h=Math.floor(s/3600); s%=3600;
  let m=Math.floor(s/60); s%=60;
  let parts=[];
  if(d) parts.push(d+"d"); if(h||d) parts.push(h+"h");
  parts.push(m+"m"); parts.push(s+"s");
  return parts.join(" ");
}
async function refresh(){
  try{
    const r = await fetch('/api/status', {cache:'no-store'});
    const d = await r.json();
    document.getElementById('fw').textContent = d.fw;
    document.getElementById('devname').textContent = d.device;
    document.getElementById('title').textContent = d.device;
    document.getElementById('dot').className = 'dot' + (d.motion ? ' on' : '');
    document.getElementById('motionText').textContent = d.motion ? 'Motion detected' : 'Clear';
    document.getElementById('lastMotion').textContent = 'Last motion: ' + fmtAgo(d.lastMotionAgoMs);
    document.getElementById('count').textContent = d.motionCount;
    document.getElementById('countToday').textContent = d.motionCountToday;
    document.getElementById('filtered').textContent = d.filteredToday + ' / ' + d.filteredCount;
    document.getElementById('sens').textContent = d.sensLevel ? d.sensLevel + ' / 10' : 'custom';
    document.getElementById('pirRaw').textContent = d.warmupLeftS > 0
      ? 'warming up (' + d.warmupLeftS + 's)' : (d.pirRaw ? 'HIGH' : 'low');
    document.getElementById('uptime').textContent = fmtDur(d.uptimeMs);
    document.getElementById('rssi').textContent = d.rssi + ' dBm';
    document.getElementById('ip').textContent = d.ip;
    document.getElementById('heap').textContent = Math.round(d.freeHeap/1024) + ' KB';
    const pill = document.getElementById('mqttPill');
    if(!d.mqttConfigured){ pill.textContent='not configured'; pill.className='pill'; }
    else if(d.mqttConnected){ pill.textContent='connected'; pill.className='pill good'; }
    else { pill.textContent='disconnected'; pill.className='pill bad'; }
  }catch(e){ /* device likely rebooting */ }
}
async function refreshHistory(){
  try{
    const r = await fetch('/api/history', {cache:'no-store'});
    const d = await r.json();
    const list = document.getElementById('historyList');
    list.innerHTML = '';
    if(!d.agoMs.length){
      list.innerHTML = '<li style="color:var(--muted);">No motion recorded yet</li>';
      return;
    }
    d.agoMs.forEach(ms=>{
      const li = document.createElement('li');
      li.style.padding = '4px 0';
      li.textContent = fmtAgo(ms);
      list.appendChild(li);
    });
  }catch(e){ /* device likely rebooting */ }
}
refresh();
refreshHistory();
setInterval(refresh, 2000);
setInterval(refreshHistory, 5000);
</script>
</body></html>
)rawliteral";

// ---------------------------------------------------------------------------
static const char SETTINGS_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Settings</title>
%STYLE%
</head><body><div class="wrap">
  <h1>Settings</h1>
  <div class="sub">Device &amp; MQTT configuration</div>
  <nav><a href="/">Dashboard</a><a href="/settings">Settings</a><a href="/update">Firmware Update</a></nav>

  <form id="form" class="card">
    <label>Device name</label>
    <input type="text" id="deviceName" maxlength="32">

    <label>MQTT ID (must be different on every detector)</label>
    <input type="text" id="mqttId" maxlength="48" autocapitalize="off" spellcheck="false">
    <p>Changing this creates a new device in Home Assistant and removes the old one. Automations need to be pointed at the new one.</p>

    <label>Extra motion hold time (seconds)</label>
    <input type="number" id="extraHoldS" min="0" max="3600">
    <div class="hint">Keeps the "motion" state active this many extra seconds after the PIR output goes low.</div>

    <h3 style="margin-top:24px;" id="sensitivity">Motion sensitivity</h3>
    <label>Sensitivity: <span class="big" id="sensVal">-</span></label>
    <input type="range" id="sensLevel" min="1" max="10" step="1">
    <div class="scale"><span>1 &middot; least sensitive</span><span>10 &middot; every trigger</span></div>
    <div class="hint" id="sensDesc"></div>
    <label style="display:flex;align-items:center;gap:8px;color:var(--text);">
      <input type="checkbox" id="custom"> Custom values</label>
    <div class="grid3">
      <div><label>Min pulse (ms)</label><input type="number" id="minPulseMs" min="0" max="10000" step="50"></div>
      <div><label>Pulses needed</label><input type="number" id="pulsesRequired" min="1" max="8"></div>
      <div><label>Within (s)</label><input type="number" id="pulseWindowS" min="0" max="600"></div>
    </div>
    <div class="hint">A PIR pulse counts only once the output stays HIGH for the minimum time.
      Motion starts only after the given number of counted pulses within the window.
      Rejected pulses show as "filtered false triggers" on the dashboard, so you can tune this.
      The module's own sensitivity knob still sets its hardware range.</div>

    <label>Ignore sensor after boot (seconds)</label>
    <input type="number" id="warmupS" min="0" max="600">
    <div class="hint">The HC-SR501 gives random triggers for about a minute after power-up.</div>

    <label>UTC offset (hours)</label>
    <input type="number" id="utcOffset" min="-12" max="14">
    <div class="hint">Used only to align the "motion events today" counter to your local midnight.</div>

    <h3 style="margin-top:24px;">MQTT (Home Assistant)</h3>
    <label>Broker host</label>
    <input type="text" id="mqttHost" placeholder="e.g. 192.168.1.10">
    <label>Broker port</label>
    <input type="number" id="mqttPort" min="1" max="65535">
    <label>Username</label>
    <input type="text" id="mqttUser">
    <label>Password</label>
    <input type="password" id="mqttPass" placeholder="(unchanged)">
    <div class="hint">Leave password blank to keep the currently saved one.</div>

    <h3 style="margin-top:24px;">Web dashboard login (optional)</h3>
    <label>Username</label>
    <input type="text" id="webUser" placeholder="leave blank to disable login">
    <label>Password</label>
    <input type="password" id="webPass" placeholder="(unchanged)">

    <button type="submit">Save settings</button>
  </form>

  <div class="card">
    <div class="actions">
      <button type="button" class="secondary" id="exportBtn">Export settings</button>
      <button type="button" class="secondary" id="importBtn">Import settings</button>
      <input type="file" id="importFile" accept=".json" style="display:none;">
    </div>
  </div>

  <div class="card">
    <div class="actions">
      <button type="button" class="secondary" id="restartBtn">Restart device</button>
      <button type="button" class="danger" id="resetBtn">Factory reset (erase Wi-Fi + settings)</button>
    </div>
  </div>
</div>
<div class="toast" id="toast"></div>
<script>
function toast(msg){
  const t=document.getElementById('toast');
  t.textContent=msg; t.classList.add('show');
  setTimeout(()=>t.classList.remove('show'), 2500);
}
async function load(){
  const r = await fetch('/api/settings', {cache:'no-store'});
  const d = await r.json();
  deviceName.value = d.deviceName;
  mqttId.value = d.mqttId;
  extraHoldS.value = Math.round(d.extraHoldMs/1000);
  mqttHost.value = d.mqttHost;
  mqttPort.value = d.mqttPort;
  mqttUser.value = d.mqttUser;
  webUser.value = d.webUser;
  utcOffset.value = d.utcOffsetHours;
  presets = d.presets;
  warmupS.value = d.warmupS;
  minPulseMs.value = d.minPulseMs; pulsesRequired.value = d.pulsesRequired; pulseWindowS.value = d.pulseWindowS;
  custom.checked = d.sensLevel === 0;
  sensLevel.value = d.sensLevel || 10;
  showSens();
}
let presets = [];
function describe(ms, n, w){
  const pulse = ms > 0 ? 'lasting at least ' + (ms/1000) + ' s' : '';
  if(n <= 1) return ms > 0 ? 'Motion on any PIR pulse ' + pulse + '; shorter glitches are ignored.'
                           : 'Every PIR pulse counts as motion (no filtering).';
  return 'Motion only after ' + n + ' PIR pulses' + (pulse ? ' ' + pulse : '') + ' within ' + w + ' s.';
}
function showSens(){
  const isCustom = custom.checked;
  [minPulseMs, pulsesRequired, pulseWindowS].forEach(el => el.disabled = !isCustom);
  sensLevel.disabled = isCustom;
  if(!isCustom && presets.length){
    const p = presets[sensLevel.value - 1];
    minPulseMs.value = p[0]; pulsesRequired.value = p[1]; pulseWindowS.value = p[2];
  }
  sensVal.textContent = isCustom ? 'custom' : sensLevel.value + ' / 10';
  sensDesc.textContent = describe(+minPulseMs.value||0, +pulsesRequired.value||1, +pulseWindowS.value||0);
}
sensLevel.addEventListener('input', showSens);
custom.addEventListener('change', showSens);
[minPulseMs, pulsesRequired, pulseWindowS].forEach(el => el.addEventListener('input', showSens));
document.getElementById('form').addEventListener('submit', async (e)=>{
  e.preventDefault();
  const body = {
    deviceName: deviceName.value,
    mqttId: mqttId.value,
    extraHoldMs: (parseInt(extraHoldS.value)||0) * 1000,
    utcOffsetHours: parseInt(utcOffset.value)||0,
    sensLevel: custom.checked ? 0 : parseInt(sensLevel.value),
    minPulseMs: parseInt(minPulseMs.value)||0,
    pulsesRequired: parseInt(pulsesRequired.value)||1,
    pulseWindowS: parseInt(pulseWindowS.value)||0,
    warmupS: parseInt(warmupS.value)||0,
    mqttHost: mqttHost.value,
    mqttPort: parseInt(mqttPort.value)||1883,
    mqttUser: mqttUser.value,
    mqttPass: mqttPass.value,
    webUser: webUser.value,
    webPass: webPass.value
  };
  const r = await fetch('/api/settings', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify(body)});
  if(r.ok){ toast('Saved. Reconnecting with new settings...'); mqttPass.value=''; webPass.value=''; }
  else toast('Save failed');
});
document.getElementById('restartBtn').addEventListener('click', async ()=>{
  if(!confirm('Restart the device now?')) return;
  await fetch('/api/restart', {method:'POST'});
  toast('Restarting...');
});
document.getElementById('resetBtn').addEventListener('click', async ()=>{
  if(!confirm('This erases Wi-Fi credentials and all settings, then reboots into setup mode. Continue?')) return;
  await fetch('/api/reset-wifi', {method:'POST'});
  toast('Resetting...');
});
document.getElementById('exportBtn').addEventListener('click', async ()=>{
  const r = await fetch('/api/settings/export', {cache:'no-store'});
  const text = await r.text();
  const blob = new Blob([text], {type:'application/json'});
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = 'motion-sensor-settings.json';
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
});
document.getElementById('importBtn').addEventListener('click', ()=>{
  document.getElementById('importFile').click();
});
document.getElementById('importFile').addEventListener('change', async (e)=>{
  const file = e.target.files[0];
  if(!file) return;
  const text = await file.text();
  try{
    JSON.parse(text);
  }catch(err){
    toast('Invalid settings file');
    return;
  }
  const r = await fetch('/api/settings/import', {method:'POST', headers:{'Content-Type':'application/json'}, body: text});
  if(r.ok){ toast('Imported. Reloading...'); setTimeout(load, 500); }
  else toast('Import failed');
  e.target.value = '';
});
load();
</script>
</body></html>
)rawliteral";

// ---------------------------------------------------------------------------
static const char UPDATE_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Firmware Update</title>
%STYLE%
</head><body><div class="wrap">
  <h1>Firmware Update</h1>
  <div class="sub">Upload a compiled .bin firmware image (OTA)</div>
  <nav><a href="/">Dashboard</a><a href="/settings">Settings</a><a href="/update">Firmware Update</a></nav>

  <form class="card" id="form">
    <input type="file" id="firmware" accept=".bin">
    <progress id="prog" value="0" max="100" style="display:none;"></progress>
    <button type="submit">Upload &amp; flash</button>
    <div class="hint">The device will reboot automatically once the update finishes.</div>
  </form>
</div>
<div class="toast" id="toast"></div>
<script>
function toast(msg){
  const t=document.getElementById('toast');
  t.textContent=msg; t.classList.add('show');
  setTimeout(()=>t.classList.remove('show'), 3500);
}
document.getElementById('form').addEventListener('submit', function(e){
  e.preventDefault();
  const file = document.getElementById('firmware').files[0];
  if(!file){ toast('Choose a .bin file first'); return; }
  const prog = document.getElementById('prog');
  prog.style.display='block';
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/update', true);
  xhr.upload.onprogress = function(evt){
    if(evt.lengthComputable) prog.value = (evt.loaded/evt.total)*100;
  };
  xhr.onload = function(){
    if(xhr.status===200){ toast('Update OK, rebooting...'); }
    else{ toast('Update failed: ' + xhr.responseText); }
  };
  xhr.onerror = function(){ toast('Upload error'); };
  const fd = new FormData();
  fd.append('firmware', file);
  xhr.send(fd);
});
</script>
</body></html>
)rawliteral";
