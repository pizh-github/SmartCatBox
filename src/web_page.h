#pragma once

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>智能猫砂盆 · 排风控制台</title>
<style>
  :root {
    --bg: #0f172a; --card: #1e293b; --muted: #94a3b8; --text: #e2e8f0;
    --accent: #38bdf8; --ok: #22c55e; --warn: #f59e0b; --bad: #ef4444;
    --border: #334155;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0; padding: 16px; background: var(--bg); color: var(--text);
    font-family: system-ui, -apple-system, "Segoe UI", "Microsoft YaHei", sans-serif;
  }
  header { display: flex; align-items: center; justify-content: space-between; gap: 12px; margin-bottom: 14px; flex-wrap: wrap; }
  h1 { font-size: 20px; margin: 0; }
  h2 { font-size: 15px; margin: 0 0 12px; color: var(--accent); }
  .badge { padding: 4px 10px; border-radius: 999px; font-size: 12px; background: #334155; }
  .badge.ok { background: rgba(34,197,94,.2); color: #86efac; }
  .badge.bad { background: rgba(239,68,68,.2); color: #fca5a5; }
  main { max-width: 1180px; margin: 0 auto; }
  .grid { display: grid; gap: 14px; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); margin-bottom: 14px; }
  .card { background: var(--card); border: 1px solid var(--border); border-radius: 14px; padding: 16px; }
  .wide { grid-column: span 2; }
  @media (max-width: 700px) { .wide { grid-column: span 1; } }
  .distance { font-size: 56px; font-weight: 700; line-height: 1.1; font-variant-numeric: tabular-nums; }
  .distance small { font-size: 18px; color: var(--muted); font-weight: 400; margin-left: 4px; }
  .distance.stale { color: var(--warn); }
  .meta { color: var(--muted); font-size: 13px; margin: 6px 0 10px; min-height: 20px; }
  canvas { width: 100%; height: 180px; display: block; background: #0b1220; border-radius: 10px; }
  .kv { display: flex; justify-content: space-between; gap: 10px; padding: 8px 0; border-bottom: 1px dashed #334155; font-size: 14px; }
  .kv:last-child { border-bottom: 0; }
  .kv span { color: var(--muted); }
  .kv b { font-weight: 600; text-align: right; word-break: break-all; }
  label { display: block; font-size: 13px; color: var(--muted); margin: 10px 0 4px; }
  input, select, button {
    font: inherit; color: var(--text); background: #0f172a; border: 1px solid var(--border);
    border-radius: 8px; padding: 8px 10px; width: 100%;
  }
  input[type=range] { padding: 0; accent-color: var(--accent); }
  input[type=file] { padding: 6px; }
  button { background: #0369a1; border-color: #0284c7; cursor: pointer; width: auto; padding: 9px 14px; }
  button:disabled { opacity: .5; cursor: not-allowed; }
  progress { width: 100%; height: 10px; margin-top: 10px; accent-color: var(--accent); }
  button:hover { background: #0284c7; }
  button.secondary { background: #334155; border-color: #475569; }
  button.secondary:hover { background: #475569; }
  .row { display: flex; gap: 10px; align-items: center; flex-wrap: wrap; }
  .row > * { flex: 1; }
  .row > button { flex: 0 0 auto; }
  .inline { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
  .value { color: var(--text); font-weight: 600; }
  pre {
    background: #0b1220; border-radius: 10px; padding: 10px; font-size: 12px;
    max-height: 220px; overflow: auto; white-space: pre-wrap; margin: 10px 0 0;
  }
  .hint { font-size: 12px; color: var(--muted); line-height: 1.6; }
  #toast { position: fixed; right: 16px; bottom: 16px; padding: 10px 14px; border-radius: 10px;
    background: #334155; opacity: 0; transition: opacity .2s; pointer-events: none; font-size: 13px; }
  #toast.show { opacity: 1; }
  #toast.ok { background: #166534; } #toast.bad { background: #991b1b; }
</style>
</head>
<body>
<header>
  <h1>智能猫砂盆排风控制台</h1>
  <div id="connBadge" class="badge">连接中…</div>
</header>
<main>
  <div class="grid">
    <div class="card wide">
      <h2>实时距离</h2>
      <div class="distance" id="distanceBox"><span id="distance">--</span><small>mm</small></div>
      <div class="meta" id="sensorMeta">等待传感器数据…</div>
      <canvas id="chart"></canvas>
    </div>
    <div class="card">
      <h2>运行状态</h2>
      <div class="kv"><span>状态</span><b id="stateName">--</b></div>
      <div class="kv"><span>风扇设定</span><b id="fanPct">--</b></div>
      <div class="kv"><span>猫在位</span><b id="catPresent">--</b></div>
      <div class="kv"><span>触发阈值</span><b id="thresholdNow">--</b></div>
      <div class="kv"><span>Wi-Fi / IP</span><b id="wifiNow">--</b></div>
      <div class="kv"><span>信号强度</span><b id="rssiNow">--</b></div>
      <div class="kv"><span>运行时间</span><b id="uptimeNow">--</b></div>
    </div>
  </div>

  <div class="grid">
    <div class="card">
      <h2>模式与手动风速</h2>
      <label for="fanMode">运行模式</label>
      <select id="fanMode">
        <option value="auto">自动（传感器联动）</option>
        <option value="manual">手动定速</option>
        <option value="off">关闭风扇</option>
      </select>
      <label for="manualSpeed">手动风速：<span class="value" id="manualSpeedVal">50</span>%</label>
      <input type="range" id="manualSpeed" min="0" max="100" step="1" value="50">
      <div class="row" style="margin-top:12px">
        <button id="applyFan">应用模式/风速</button>
      </div>
      <p class="hint">手动风速经 NPN 三极管反相后输出，固件已自动换算占空比，无需在页面上取反。</p>
    </div>

    <div class="card">
      <h2>自动参数</h2>
      <div class="inline">
        <div><label>低速 (%)</label><input type="number" id="lowSpeed" min="0" max="100"></div>
        <div><label>高速 (%)</label><input type="number" id="highSpeed" min="0" max="100"></div>
        <div><label>猫在位风速 (%)</label><input type="number" id="catSpeed" min="0" max="100"></div>
        <div><label>距离阈值 (mm)</label><input type="number" id="threshold" min="10" max="500"></div>
        <div><label>离开延时 (秒)</label><input type="number" id="leaveDelaySec" min="1" max="600"></div>
        <div><label>高速持续 (秒)</label><input type="number" id="highDurationSec" min="1" max="3600"></div>
        <div><label>检测去抖 (ms)</label><input type="number" id="debounceMs" min="50" max="5000"></div>
        <div><label>采样周期 (ms)</label><input type="number" id="sampleIntervalMs" min="50" max="1000"></div>
      </div>
      <div class="row" style="margin-top:12px"><button id="saveConfig">应用自动参数</button></div>
    </div>

    <div class="card">
      <h2>传感器校准</h2>
      <p class="hint">记录空盆距离与有猫/遮挡距离，阈值取中间值。</p>
      <div class="inline">
        <div><label>空盆距离 D_empty</label><input type="number" id="dEmpty" placeholder="mm"></div>
        <div><label>有猫距离 D_cat</label><input type="number" id="dCat" placeholder="mm"></div>
      </div>
      <div class="row" style="margin-top:10px">
        <button class="secondary" id="captureEmpty">记录当前为空盆</button>
        <button class="secondary" id="captureCat">记录当前为有猫</button>
      </div>
      <div class="row" style="margin-top:10px">
        <button id="calcThreshold">计算中间值并填入阈值</button>
      </div>
      <p class="hint" id="calResult">尚未记录校准点。</p>
    </div>
  </div>

  <div class="grid">
    <div class="card">
      <h2>配置说明</h2>
      <p class="hint">所有可配置项统一位于固件源码 <code>src/config.h</code>：Wi-Fi 账号与密码、热点、引脚、PWM 以及默认运行参数。修改后重新编译并烧录即可生效。</p>
      <p class="hint">页面上修改的模式、风速与自动参数即时生效，设备重启后会恢复为 <code>config.h</code> 中的默认值。</p>
      <div class="kv"><span>固件版本</span><b id="fwVersion">--</b></div>
    </div>

    <div class="card">
      <h2>固件升级（OTA）</h2>
      <p class="hint">选择 PlatformIO 编译生成的 <code>.pio/build/esp32c3/firmware.bin</code>，上传完成后设备自动重启。</p>
      <label for="otaFile">固件文件 (.bin)</label>
      <input type="file" id="otaFile" accept=".bin">
      <div class="row" style="margin-top:12px"><button id="uploadOta">上传并升级</button></div>
      <progress id="otaProgress" max="100" value="0"></progress>
      <div class="hint" id="otaStatus">未选择文件</div>
    </div>

    <div class="card">
      <h2>HTTP 远程调试</h2>
      <div class="row">
        <button class="secondary" id="toggleTelemetry">开启遥测</button>
        <button class="secondary" id="scanI2c">I2C 扫描</button>
        <button class="secondary" id="refreshLogs">刷新日志</button>
        <button class="secondary" id="rebootBtn">重启设备</button>
      </div>
      <style>#logs { max-height: 320px; }</style>
      <pre id="logs">加载中…</pre>
      <p class="hint">遥测日志默认关闭；点击“开启遥测”后每秒记录一条距离/状态/风速信息，日志最多保留 1000 条。日志每秒自动刷新并与串口输出同步。接口：/api/status、/api/config、/api/fan、/api/logs、/api/ota、/api/telemetry、/api/wifi/scan、/api/i2c-scan</p>
    </div>
  </div>
</main>
<div id="toast"></div>

<script>
const $ = id => document.getElementById(id);
const history = [];
const MAX_POINTS = 180;
let lastStatus = null;
let formFilled = false;
let dEmpty = null;
let dCat = null;

const STATE_NAMES = {
  AUTO_LOW: '自动 · 低速待机',
  AUTO_CAT: '自动 · 猫在位',
  AUTO_DELAY: '自动 · 离开延时',
  AUTO_HIGH: '自动 · 高速排风',
  MANUAL: '手动定速',
  OFF: '关闭风扇',
  NO_SENSOR: '未检测到传感器'
};

function toast(msg, kind = '') {
  const el = $('toast');
  el.textContent = msg;
  el.className = 'show ' + kind;
  clearTimeout(el._timer);
  el._timer = setTimeout(() => { el.className = kind; }, 2200);
}

async function api(path, opts = {}) {
  const res = await fetch(path, opts);
  let data = {};
  try { data = await res.json(); } catch (e) {}
  if (!res.ok) throw new Error(data.error || ('HTTP ' + res.status));
  return data;
}

function postJson(path, body) {
  return api(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body)
  });
}

function fmtUptime(ms) {
  const s = Math.floor(ms / 1000);
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sec = s % 60;
  return (h ? h + '时' : '') + (m ? m + '分' : '') + sec + '秒';
}

function drawChart() {
  const canvas = $('chart');
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth;
  const h = canvas.clientHeight;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
  }
  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);

  const pad = { l: 38, r: 10, t: 10, b: 20 };
  const plotW = w - pad.l - pad.r;
  const plotH = h - pad.t - pad.b;

  ctx.strokeStyle = '#1e293b';
  ctx.lineWidth = 1;
  ctx.beginPath();
  for (let i = 0; i <= 4; i++) {
    const y = pad.t + plotH * i / 4;
    ctx.moveTo(pad.l, y);
    ctx.lineTo(w - pad.r, y);
  }
  ctx.stroke();

  if (history.length < 2) {
    ctx.fillStyle = '#64748b';
    ctx.font = '12px sans-serif';
    ctx.fillText('等待距离数据…', pad.l + 8, pad.t + 20);
    return;
  }

  let minVal = Infinity, maxVal = 0;
  for (const p of history) {
    if (p.d < minVal) minVal = p.d;
    if (p.d > maxVal) maxVal = p.d;
  }
  if (lastStatus && lastStatus.thresholdMm) {
    minVal = Math.min(minVal, lastStatus.thresholdMm);
    maxVal = Math.max(maxVal, lastStatus.thresholdMm);
  }
  if (maxVal - minVal < 20) { maxVal += 15; minVal -= 15; }
  minVal = Math.max(0, Math.floor((minVal - 10) / 10) * 10);
  maxVal = Math.ceil((maxVal + 10) / 10) * 10;

  const xOf = i => pad.l + plotW * i / (MAX_POINTS - 1);
  const yOf = v => pad.t + plotH * (1 - (v - minVal) / (maxVal - minVal));

  if (lastStatus && lastStatus.thresholdMm) {
    const ty = yOf(lastStatus.thresholdMm);
    ctx.strokeStyle = 'rgba(245,158,11,.8)';
    ctx.setLineDash([6, 4]);
    ctx.beginPath();
    ctx.moveTo(pad.l, ty);
    ctx.lineTo(w - pad.r, ty);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = 'rgba(245,158,11,.9)';
    ctx.font = '11px sans-serif';
    ctx.fillText('阈值 ' + lastStatus.thresholdMm + 'mm', pad.l + 4, Math.max(pad.t + 10, ty - 4));
  }

  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 2;
  ctx.beginPath();
  const offset = MAX_POINTS - history.length;
  history.forEach((p, i) => {
    const x = xOf(offset + i);
    const y = yOf(p.d);
    if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
  });
  ctx.stroke();

  const latest = history[history.length - 1];
  ctx.fillStyle = '#38bdf8';
  ctx.beginPath();
  ctx.arc(xOf(offset + history.length - 1), yOf(latest.d), 3, 0, Math.PI * 2);
  ctx.fill();

  ctx.fillStyle = '#94a3b8';
  ctx.font = '11px sans-serif';
  ctx.fillText(maxVal + 'mm', 4, pad.t + 10);
  ctx.fillText(minVal + 'mm', 4, pad.t + plotH);
}

function renderStatus(s) {
  lastStatus = s;
  const box = $('distanceBox');
  const valid = s.rangeValid && s.distanceMm >= 0;
  $('distance').textContent = s.distanceMm >= 0 ? s.distanceMm : '--';
  box.classList.toggle('stale', !valid);

  let meta = '';
  if (!s.sensorPresent) {
    meta = '未检测到 VL6180X，请检查 I2C 接线（SCL=GPIO0，SDA=GPIO1，3.3V 供电）。';
  } else if (!s.rangeValid) {
    meta = '测距无效：状态码 ' + s.rangeStatus + '，显示上次有效值。';
  } else {
    meta = '原始值 ' + s.rawDistanceMm + ' mm · 状态码 ' + s.rangeStatus + ' · 采样周期 ' + s.sampleIntervalMs + ' ms';
  }
  $('sensorMeta').textContent = meta;

  $('stateName').textContent = STATE_NAMES[s.state] || s.state;
  $('fwVersion').textContent = s.version || '--';
  $('toggleTelemetry').textContent = s.telemetryEnabled ? '关闭遥测' : '开启遥测';
  $('fanPct').textContent = s.fanPct + '%';
  $('catPresent').textContent = s.catPresent ? '是' : '否';
  $('thresholdNow').textContent = s.thresholdMm + ' mm';
  $('wifiNow').textContent = (s.apMode ? 'AP ' : '') + (s.wifiSsid || (s.apMode ? 'SmartCatBox-AP' : '—')) + ' · ' + (s.ip || '—');
  $('rssiNow').textContent = s.apMode ? '—（AP 模式）' : (s.rssi + ' dBm');
  $('uptimeNow').textContent = fmtUptime(s.uptimeMs);

  if (valid) {
    history.push({ t: Date.now(), d: s.distanceMm });
    while (history.length > MAX_POINTS) history.shift();
  }
  drawChart();

  if (!formFilled) {
    formFilled = true;
    fillConfig(s.config);
  }
}

function fillConfig(c) {
  $('fanMode').value = c.mode;
  $('lowSpeed').value = c.lowSpeed;
  $('highSpeed').value = c.highSpeed;
  $('catSpeed').value = c.catSpeed;
  $('threshold').value = c.thresholdMm;
  $('leaveDelaySec').value = c.leaveDelaySec;
  $('highDurationSec').value = c.highDurationSec;
  $('debounceMs').value = c.debounceMs;
  $('sampleIntervalMs').value = c.sampleIntervalMs;
  $('manualSpeed').value = c.manualSpeed;
  $('manualSpeedVal').textContent = c.manualSpeed;
}

async function pollStatus() {
  try {
    const s = await api('/api/status');
    $('connBadge').textContent = '在线 · ' + (s.ip || 'HTTP');
    $('connBadge').className = 'badge ok';
    renderStatus(s);
  } catch (e) {
    $('connBadge').textContent = '连接断开';
    $('connBadge').className = 'badge bad';
  } finally {
    setTimeout(pollStatus, 250);
  }
}

$('manualSpeed').addEventListener('input', e => {
  $('manualSpeedVal').textContent = e.target.value;
});

$('applyFan').addEventListener('click', async () => {
  try {
    await postJson('/api/fan', {
      mode: $('fanMode').value,
      speed: Number($('manualSpeed').value)
    });
    toast('已应用模式/风速', 'ok');
  } catch (e) { toast('失败：' + e.message, 'bad'); }
});

$('saveConfig').addEventListener('click', async () => {
  const payload = {
    lowSpeed: Number($('lowSpeed').value),
    highSpeed: Number($('highSpeed').value),
    catSpeed: Number($('catSpeed').value),
    thresholdMm: Number($('threshold').value),
    leaveDelaySec: Number($('leaveDelaySec').value),
    highDurationSec: Number($('highDurationSec').value),
    debounceMs: Number($('debounceMs').value),
    sampleIntervalMs: Number($('sampleIntervalMs').value)
  };
  try {
    await postJson('/api/config', payload);
    toast('自动参数已应用（重启后恢复 config.h 默认值）', 'ok');
  } catch (e) { toast('保存失败：' + e.message, 'bad'); }
});

function updateCalibration() {
  $('dEmpty').value = dEmpty === null ? '' : dEmpty;
  $('dCat').value = dCat === null ? '' : dCat;
  if (dEmpty !== null && dCat !== null) {
    const mid = Math.round((dEmpty + dCat) / 2);
    $('calResult').textContent = '中间阈值 = (' + dEmpty + ' + ' + dCat + ') / 2 = ' + mid + ' mm';
  } else {
    $('calResult').textContent = '已记录：' + (dEmpty === null ? '空盆未记录' : '空盆 ' + dEmpty + 'mm') +
      '，' + (dCat === null ? '有猫未记录' : '有猫 ' + dCat + 'mm');
  }
}

$('captureEmpty').addEventListener('click', () => {
  if (!lastStatus || !lastStatus.rangeValid) return toast('当前没有有效距离', 'bad');
  dEmpty = lastStatus.distanceMm;
  updateCalibration();
});
$('captureCat').addEventListener('click', () => {
  if (!lastStatus || !lastStatus.rangeValid) return toast('当前没有有效距离', 'bad');
  dCat = lastStatus.distanceMm;
  updateCalibration();
});
$('calcThreshold').addEventListener('click', () => {
  if (dEmpty === null || dCat === null) return toast('请先记录两个校准点', 'bad');
  $('threshold').value = Math.round((dEmpty + dCat) / 2);
  toast('已填入阈值，记得点击“应用自动参数”', 'ok');
});

async function loadLogs() {
  const el = $('logs');
  try {
    const data = await api('/api/logs');
    const stick = el.scrollTop + el.clientHeight >= el.scrollHeight - 30;
    const logs = data.logs || [];
    const header = '日志 ' + logs.length + '/' + (data.capacity || '-') + ' 条（自动刷新 1s）\n' +
      '────────────────────────────────────────\n';
    el.textContent = header + (logs.join('\n') || '暂无日志');
    if (stick) el.scrollTop = el.scrollHeight;
  } catch (e) {
    el.textContent = '读取日志失败：' + e.message;
  }
}
$('refreshLogs').addEventListener('click', loadLogs);

$('otaFile').addEventListener('change', e => {
  const f = e.target.files[0];
  $('otaStatus').textContent = f ? ('已选择：' + f.name + '（' + Math.round(f.size / 1024) + ' KB）') : '未选择文件';
  $('otaProgress').value = 0;
});

$('uploadOta').addEventListener('click', () => {
  const file = $('otaFile').files[0];
  if (!file) return toast('请先选择 .bin 固件文件', 'bad');
  if (!/\.bin$/i.test(file.name)) return toast('请选择 .bin 固件文件', 'bad');
  if (!confirm('确定上传并升级固件吗？上传完成后设备会自动重启。')) return;

  const btn = $('uploadOta');
  btn.disabled = true;
  $('otaProgress').value = 0;
  $('otaStatus').textContent = '正在上传：0%';

  const fd = new FormData();
  fd.append('firmware', file, file.name);

  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/api/ota');
  xhr.timeout = 180000;

  xhr.upload.onprogress = e => {
    if (!e.lengthComputable) return;
    const pct = Math.round(e.loaded / e.total * 100);
    $('otaProgress').value = pct;
    $('otaStatus').textContent = '正在上传：' + pct + '%（' +
      Math.round(e.loaded / 1024) + ' / ' + Math.round(e.total / 1024) + ' KB）';
  };

  xhr.onload = () => {
    let data = {};
    try { data = JSON.parse(xhr.responseText); } catch (e) {}
    if (xhr.status >= 200 && xhr.status < 300 && data.ok) {
      $('otaProgress').value = 100;
      $('otaStatus').textContent = '升级成功，设备正在重启，约 6 秒后自动刷新…';
      toast('OTA 升级成功，设备重启中', 'ok');
      setTimeout(() => location.reload(), 6000);
    } else {
      const msg = data.error || ('HTTP ' + xhr.status);
      $('otaStatus').textContent = '升级失败：' + msg;
      toast('OTA 升级失败：' + msg, 'bad');
      btn.disabled = false;
    }
  };
  xhr.onerror = () => {
    $('otaStatus').textContent = '上传中断或连接失败';
    toast('OTA 上传中断', 'bad');
    btn.disabled = false;
  };
  xhr.ontimeout = () => {
    $('otaStatus').textContent = '上传超时';
    toast('OTA 上传超时', 'bad');
    btn.disabled = false;
  };

  xhr.send(fd);
});

$('toggleTelemetry').addEventListener('click', async () => {
  const target = lastStatus ? !lastStatus.telemetryEnabled : true;
  try {
    await postJson('/api/telemetry', { enabled: target });
    $('toggleTelemetry').textContent = target ? '关闭遥测' : '开启遥测';
    toast(target ? '遥测日志已开启' : '遥测日志已关闭', 'ok');
    loadLogs();
  } catch (e) { toast('切换遥测失败：' + e.message, 'bad'); }
});

$('scanI2c').addEventListener('click', async () => {
  try {
    const data = await api('/api/i2c-scan');
    const addrs = (data.addresses || []).map(a => '0x' + a.toString(16).toUpperCase().padStart(2, '0'));
    $('logs').textContent += '\n[I2C] 发现设备: ' + (addrs.length ? addrs.join(', ') : '无');
  } catch (e) { toast('I2C 扫描失败：' + e.message, 'bad'); }
});

$('rebootBtn').addEventListener('click', async () => {
  if (!confirm('确定重启设备吗？')) return;
  try {
    await postJson('/api/reboot', {});
    toast('设备即将重启…', 'ok');
  } catch (e) { toast('重启请求失败：' + e.message, 'bad'); }
});

window.addEventListener('resize', drawChart);
drawChart();
pollStatus();
loadLogs();
setInterval(loadLogs, 1000);
</script>
</body>
</html>
)HTML";
