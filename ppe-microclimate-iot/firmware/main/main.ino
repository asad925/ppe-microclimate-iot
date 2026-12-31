#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>

// -------- Hardware Pins --------
const int FAN1_PIN = 25;
const int FAN2_PIN = 26;
const int VIB_PIN  = 27;
const int SDA_PIN  = 21;
const int SCL_PIN  = 22;

// -------- Hotspot & Captive Portal --------
const char* AP_SSID = "ThermalPad-Node";
const char* AP_PASS = "padcare123";
const byte DNS_PORT = 53;

IPAddress apIP(192, 168, 4, 1);
DNSServer dnsServer;
WebServer server(80);
Preferences prefs;
Adafruit_BME280 bme;

bool bmeOk = false;
float currentTemp = NAN;
float currentHum  = NAN;

// -------- Control Modes & Settings --------
// 0 = AUTO, 1 = FORCE_ON, 2 = FORCE_OFF
int fan1Mode = 0;
int fan2Mode = 0;
bool linkFans = true;

float fanOnTemp  = 28.0;
float fanOffTemp = 25.0;
float fanOnHum   = 75.0;
float fanOffHum  = 65.0;

float vibTempThreshold = 35.0;
float vibHumThreshold  = 85.0;
unsigned long vibIntervalSec = 60;
int vibPulseCount = 5;
unsigned long vibPulseMs = 1000;

// Manual Timed Run
unsigned long fan1TimerEndMs = 0;
unsigned long fan2TimerEndMs = 0;

// Hardware Test Sequence State
bool testActive = false;
int testStep = 0;
unsigned long testStepStartMs = 0;
bool testFan1 = false;
bool testFan2 = false;
bool testVib  = false;

bool fan1State = false;
bool fan2State = false;
bool vibState  = false;

// Extreme vibration pulse state machine
bool pulseActive = false;
int pulsesRemaining = 0;
bool pulsePinHigh = false;
unsigned long lastCycleStartMs = 0;
unsigned long lastStepMs = 0;
unsigned long lastSensorMs = 0;

const bool ACTIVE_LOW_RELAYS = false;

void writeOutput(int pin, bool on) {
  uint8_t level = on ? (ACTIVE_LOW_RELAYS ? LOW : HIGH)
                     : (ACTIVE_LOW_RELAYS ? HIGH : LOW);
  digitalWrite(pin, level);
}

unsigned long remainingSec(unsigned long endMs, unsigned long now) {
  if (endMs == 0 || (long)(endMs - now) <= 0) return 0;
  return (endMs - now + 999UL) / 1000UL;
}

void loadSettings() {
  prefs.begin("thermalpad", true);
  fan1Mode = prefs.getInt("f1m", 0);
  fan2Mode = prefs.getInt("f2m", 0);
  linkFans = prefs.getBool("link", true);

  fanOnTemp  = prefs.getFloat("fot", 28.0);
  fanOffTemp = prefs.getFloat("fft", 25.0);
  fanOnHum   = prefs.getFloat("foh", 75.0);
  fanOffHum  = prefs.getFloat("ffh", 65.0);

  vibTempThreshold = prefs.getFloat("vt", 35.0);
  vibHumThreshold  = prefs.getFloat("vh", 85.0);
  vibIntervalSec   = prefs.getULong("vi", 60);
  vibPulseCount    = prefs.getInt("vc", 5);
  prefs.end();
}

void saveSettings() {
  prefs.begin("thermalpad", false);
  prefs.putInt("f1m", fan1Mode);
  prefs.putInt("f2m", fan2Mode);
  prefs.putBool("link", linkFans);

  prefs.putFloat("fot", fanOnTemp);
  prefs.putFloat("fft", fanOffTemp);
  prefs.putFloat("foh", fanOnHum);
  prefs.putFloat("ffh", fanOffHum);

  prefs.putFloat("vt", vibTempThreshold);
  prefs.putFloat("vh", vibHumThreshold);
  prefs.putULong("vi", vibIntervalSec);
  prefs.putInt("vc", vibPulseCount);
  prefs.end();
}

bool isExtremeCondition() {
  bool tempExtreme = (!isnan(currentTemp) && currentTemp >= vibTempThreshold);
  bool humExtreme  = (!isnan(currentHum)  && currentHum  >= vibHumThreshold);
  return tempExtreme || humExtreme;
}

void updateTestSequence(unsigned long now) {
  if (!testActive) {
    testFan1 = false;
    testFan2 = false;
    testVib  = false;
    return;
  }

  unsigned long elapsed = now - testStepStartMs;
  switch (testStep) {
    case 0:
      testFan1 = true; testFan2 = false; testVib = false;
      if (elapsed >= 2000) { testStep = 1; testStepStartMs = now; }
      break;
    case 1:
      testFan1 = false; testFan2 = true; testVib = false;
      if (elapsed >= 2000) { testStep = 2; testStepStartMs = now; }
      break;
    case 2:
      testFan1 = true; testFan2 = true; testVib = false;
      if (elapsed >= 2000) { testStep = 3; testStepStartMs = now; }
      break;
    case 3:
      testFan1 = false; testFan2 = false;
      if (elapsed < 1000) testVib = true;
      else if (elapsed < 1700) testVib = false;
      else if (elapsed < 2700) testVib = true;
      else if (elapsed < 3400) testVib = false;
      else if (elapsed < 4400) testVib = true;
      else if (elapsed < 5100) testVib = false;
      else { testVib = false; testActive = false; testStep = 0; }
      break;
    default:
      testActive = false; testStep = 0;
      break;
  }
}

void updateFans(unsigned long now) {
  if (testActive) {
    fan1State = testFan1;
    fan2State = testFan2;
    writeOutput(FAN1_PIN, fan1State);
    writeOutput(FAN2_PIN, fan2State);
    return;
  }

  bool hasTemp = !isnan(currentTemp);
  bool hasHum  = !isnan(currentHum);

  bool autoTriggerOn  = (hasTemp && currentTemp >= fanOnTemp) ||
                        (hasHum  && currentHum  >= fanOnHum);
  bool autoTriggerOff = (!hasTemp || currentTemp <= fanOffTemp) &&
                        (!hasHum  || currentHum  <= fanOffHum);

  static bool autoFanState = false;
  if (autoTriggerOn) autoFanState = true;
  else if (autoTriggerOff) autoFanState = false;

  bool f1TimerOn = (remainingSec(fan1TimerEndMs, now) > 0);
  bool f2TimerOn = (remainingSec(fan2TimerEndMs, now) > 0);

  // FORCE OFF (2) সবকিছুর ওপরে প্রাধান্য পাবে (Test ছাড়া)
  if (fan1Mode == 2) fan1State = false;
  else if (fan1Mode == 1 || f1TimerOn) fan1State = true;
  else fan1State = autoFanState;

  if (fan2Mode == 2) {
    fan2State = false;
  } else if (fan2Mode == 1 || f2TimerOn) {
    fan2State = true;
  } else if (linkFans && fan1Mode == 0 && fan2Mode == 0) {
    fan2State = fan1State;
  } else {
    fan2State = autoFanState;
  }

  writeOutput(FAN1_PIN, fan1State);
  writeOutput(FAN2_PIN, fan2State);
}

void updateVibrationPulse(unsigned long now) {
  if (testActive) {
    vibState = testVib;
    writeOutput(VIB_PIN, vibState);
    return;
  }

  bool extreme = isExtremeCondition();
  if (!extreme) {
    pulseActive = false;
    pulsesRemaining = 0;
    pulsePinHigh = false;
    vibState = false;
    writeOutput(VIB_PIN, false);
    return;
  }

  unsigned long intervalMs = max(5UL, vibIntervalSec) * 1000UL;

  if (!pulseActive && (now - lastCycleStartMs >= intervalMs || lastCycleStartMs == 0)) {
    lastCycleStartMs = now;
    pulseActive = true;
    pulsesRemaining = max(1, vibPulseCount);
    pulsePinHigh = true;
    lastStepMs = now;
    vibState = true;
    writeOutput(VIB_PIN, true);
  }

  if (pulseActive && (now - lastStepMs >= vibPulseMs)) {
    lastStepMs = now;
    if (pulsePinHigh) {
      pulsePinHigh = false;
      vibState = false;
      writeOutput(VIB_PIN, false);
      pulsesRemaining--;
      if (pulsesRemaining <= 0) pulseActive = false;
    } else {
      pulsePinHigh = true;
      vibState = true;
      writeOutput(VIB_PIN, true);
    }
  }
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>ThermalPad Slider UI</title>
  <style>
    :root { --bg:#0b1120; --card:#111c33; --line:#233554; --accent:#38bdf8; --ok:#22c55e; --off:#ef4444; --warn:#f59e0b; }
    body { font-family: system-ui, sans-serif; background:var(--bg); color:#e2e8f0; margin:0; padding:14px; }
    .wrap { max-width:700px; margin:0 auto; }
    .card { background:var(--card); border:1px solid var(--line); border-radius:16px; padding:16px; margin-bottom:14px; }
    h1 { margin:0; font-size:1.35rem; color:var(--accent); }
    .sub { color:#94a3b8; font-size:0.86rem; margin-top:2px; }
    .grid2 { display:grid; grid-template-columns:1fr 1fr; gap:12px; }
    .grid3 { display:grid; grid-template-columns:repeat(3,1fr); gap:8px; }
    .stat { background:#0b1120; border:1px solid var(--line); border-radius:12px; padding:12px; text-align:center; }
    .val { font-size:1.55rem; font-weight:700; margin-top:4px; }
    .pills { display:flex; flex-wrap:wrap; gap:8px; margin-top:12px; }
    .pill { padding:5px 10px; border-radius:999px; font-size:0.8rem; font-weight:600; background:#1e293b; }
    .on { background:rgba(34,197,94,.18); color:#86efac; border:1px solid rgba(34,197,94,.4); }
    .off { background:rgba(239,68,68,.16); color:#fca5a5; border:1px solid rgba(239,68,68,.35); }
    .slider-box { margin-top:14px; }
    .slider-top { display:flex; justify-content:space-between; font-size:0.9rem; margin-bottom:6px; }
    .slider-val { color:var(--accent); font-weight:700; }
    input[type=range] { width:100%; accent-color:var(--accent); height:8px; cursor:pointer; }
    button { border:0; border-radius:12px; padding:11px 12px; font-weight:700; cursor:pointer; color:#fff; background:#0284c7; }
    button.off-btn { background:#b91c1c; }
    button.auto-btn { background:#334155; }
    button.on-btn { background:#15803d; }
    button.warn-btn { background:#b45309; }
    button.save-btn { width:100%; margin-top:16px; padding:13px; font-size:1rem; background:linear-gradient(90deg,#0284c7,#0ea5e9); }
    .fan-row { background:#0b1120; border:1px solid var(--line); border-radius:12px; padding:12px; margin-top:10px; }
    .fan-title { font-weight:700; margin-bottom:8px; display:flex; justify-content:space-between; }
    .switch-row { display:flex; align-items:center; justify-content:space-between; margin-top:12px; font-size:0.92rem; }
    .msg { margin-top:10px; font-size:0.88rem; color:#7dd3fc; min-height:20px; }
  </style>
</head>
<body>
<div class="wrap">
  <div class="card">
    <h1>ThermalPad Control</h1>
    <div class="sub">Slider-only cold-climate padding controller</div>
    <div class="grid2" style="margin-top:12px;">
      <div class="stat"><div>Temperature</div><div class="val" id="temp">-- °C</div></div>
      <div class="stat"><div>Humidity</div><div class="val" id="hum">-- %</div></div>
    </div>
    <div class="pills">
      <span class="pill off" id="f1Badge">Fan 1: OFF</span>
      <span class="pill off" id="f2Badge">Fan 2: OFF</span>
      <span class="pill off" id="vibBadge">Vib: OFF</span>
      <span class="pill" id="timerBadge">Timers: 0s</span>
    </div>
  </div>

  <div class="card">
    <div style="font-weight:700; font-size:1rem;">Instant Fan Power (Overrides Timer)</div>
    <div class="grid3" style="margin-top:10px;">
      <button class="off-btn" onclick="setBothMode(2)">ALL OFF</button>
      <button class="auto-btn" onclick="setBothMode(0)">ALL AUTO</button>
      <button class="on-btn" onclick="setBothMode(1)">ALL ON</button>
    </div>

    <div class="fan-row">
      <div class="fan-title"><span>Fan 1 (GPIO 25)</span><span id="f1ModeLbl">AUTO</span></div>
      <div class="grid3">
        <button class="off-btn" onclick="setSingleMode(1,2)">OFF</button>
        <button class="auto-btn" onclick="setSingleMode(1,0)">AUTO</button>
        <button class="on-btn" onclick="setSingleMode(1,1)">ON</button>
      </div>
    </div>

    <div class="fan-row">
      <div class="fan-title"><span>Fan 2 (GPIO 26)</span><span id="f2ModeLbl">AUTO</span></div>
      <div class="grid3">
        <button class="off-btn" onclick="setSingleMode(2,2)">OFF</button>
        <button class="auto-btn" onclick="setSingleMode(2,0)">AUTO</button>
        <button class="on-btn" onclick="setSingleMode(2,1)">ON</button>
      </div>
    </div>

    <div class="switch-row">
      <span>Link Fan 2 to Fan 1 in AUTO</span>
      <input type="checkbox" id="linkFans" style="width:20px;height:20px;accent-color:var(--accent);" />
    </div>
  </div>

  <div class="card">
    <div style="font-weight:700; font-size:1rem;">Manual Timer (Slide &amp; Start)</div>
    <div class="slider-box">
      <div class="slider-top"><span>Duration</span><span class="slider-val" id="timerVal">60 min</span></div>
      <input type="range" id="timerSlider" min="5" max="360" step="5" value="60" oninput="syncLabels()" />
    </div>
    <div class="grid3" style="margin-top:10px;">
      <button onclick="startTimer('both')">Start Both</button>
      <button class="auto-btn" onclick="startTimer('1')">Fan 1 Only</button>
      <button class="off-btn" onclick="cancelAllTimers()">Stop Timer</button>
    </div>
  </div>

  <div class="card">
    <div style="font-weight:700; font-size:1rem;">Auto Fan &amp; Vibration Sliders</div>

    <div class="slider-box">
      <div class="slider-top"><span>Fan ON Temp</span><span class="slider-val" id="fotVal">28.0 °C</span></div>
      <input type="range" id="fanOnTemp" min="10" max="50" step="0.5" value="28" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Fan OFF Temp</span><span class="slider-val" id="fftVal">25.0 °C</span></div>
      <input type="range" id="fanOffTemp" min="5" max="45" step="0.5" value="25" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Fan ON Humidity</span><span class="slider-val" id="fohVal">75 %</span></div>
      <input type="range" id="fanOnHum" min="30" max="98" step="1" value="75" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Fan OFF Humidity</span><span class="slider-val" id="ffhVal">65 %</span></div>
      <input type="range" id="fanOffHum" min="20" max="95" step="1" value="65" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Extreme Vib Temp</span><span class="slider-val" id="vtVal">35.0 °C</span></div>
      <input type="range" id="vibTempThreshold" min="20" max="60" step="0.5" value="35" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Extreme Vib Humidity</span><span class="slider-val" id="vhVal">85 %</span></div>
      <input type="range" id="vibHumThreshold" min="50" max="100" step="1" value="85" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Pulse Repeat Interval</span><span class="slider-val" id="viVal">60 sec</span></div>
      <input type="range" id="vibIntervalSec" min="15" max="300" step="5" value="60" oninput="syncLabels()" />
    </div>

    <div class="slider-box">
      <div class="slider-top"><span>Pulses per Cycle</span><span class="slider-val" id="vcVal">5x</span></div>
      <input type="range" id="vibPulseCount" min="1" max="15" step="1" value="5" oninput="syncLabels()" />
    </div>

    <button class="save-btn" onclick="saveConfig()">Save Slider Settings</button>
    <div class="msg" id="msg"></div>
  </div>

  <div class="card">
    <div style="font-weight:700; font-size:1rem;">Hardware Test (Fans + Vibration)</div>
    <div class="grid2" style="margin-top:10px;">
      <button class="warn-btn" onclick="sendTest('run')">Run Test Cycle</button>
      <button class="auto-btn" onclick="sendTest('stop')">Stop Test</button>
    </div>
  </div>
</div>

<script>
const modeNames = ['AUTO','FORCE ON','FORCE OFF'];
let currentF1Mode = 0, currentF2Mode = 0;

function syncLabels() {
  timerVal.textContent = timerSlider.value + ' min';
  fotVal.textContent   = parseFloat(fanOnTemp.value).toFixed(1) + ' °C';
  fftVal.textContent   = parseFloat(fanOffTemp.value).toFixed(1) + ' °C';
  fohVal.textContent   = fanOnHum.value + ' %';
  ffhVal.textContent   = fanOffHum.value + ' %';
  vtVal.textContent    = parseFloat(vibTempThreshold.value).toFixed(1) + ' °C';
  vhVal.textContent    = vibHumThreshold.value + ' %';
  viVal.textContent    = vibIntervalSec.value + ' sec';
  vcVal.textContent    = vibPulseCount.value + 'x';
  f1ModeLbl.textContent = modeNames[currentF1Mode] || 'AUTO';
  f2ModeLbl.textContent = modeNames[currentF2Mode] || 'AUTO';
}

async function postJson(url, obj) {
  return fetch(url, {
    method: 'POST',
    headers: {'Content-Type':'application/json'},
    body: JSON.stringify(obj)
  });
}

async function saveConfig() {
  const payload = {
    linkFans: linkFans.checked,
    fan1Mode: currentF1Mode,
    fan2Mode: currentF2Mode,
    fanOnTemp: parseFloat(fanOnTemp.value),
    fanOffTemp: parseFloat(fanOffTemp.value),
    fanOnHum: parseFloat(fanOnHum.value),
    fanOffHum: parseFloat(fanOffHum.value),
    vibTempThreshold: parseFloat(vibTempThreshold.value),
    vibHumThreshold: parseFloat(vibHumThreshold.value),
    vibIntervalSec: parseInt(vibIntervalSec.value),
    vibPulseCount: parseInt(vibPulseCount.value)
  };
  const r = await postJson('/api/config', payload);
  msg.textContent = r.ok ? 'Slider settings saved!' : 'Save failed.';
  refreshStatus();
}

async function setSingleMode(fan, mode) {
  if (fan === 1) currentF1Mode = mode;
  else currentF2Mode = mode;
  if (mode === 2) {
    await postJson('/api/timer', { target: fan === 1 ? '1' : '2', minutes: 0 });
  }
  syncLabels();
  await saveConfig();
}

async function setBothMode(mode) {
  currentF1Mode = mode;
  currentF2Mode = mode;
  if (mode === 2) await postJson('/api/timer', { target: 'both', minutes: 0 });
  syncLabels();
  await saveConfig();
}

async function startTimer(target) {
  if (target === 'both' || target === '1') currentF1Mode = 0;
  if (target === 'both' || target === '2') currentF2Mode = 0;
  await postJson('/api/timer', { target, minutes: parseInt(timerSlider.value) });
  await saveConfig();
  msg.textContent = 'Timer started!';
}

async function cancelAllTimers() {
  await postJson('/api/timer', { target: 'both', minutes: 0 });
  msg.textContent = 'All timers stopped.';
  refreshStatus();
}

async function sendTest(action) {
  await postJson('/api/test', { action });
  msg.textContent = action === 'run' ? 'Hardware test running...' : 'Test stopped.';
  refreshStatus();
}

async function refreshStatus() {
  const r = await fetch('/api/status');
  const d = await r.json();
  temp.textContent = isNaN(d.temp) ? 'N/A' : d.temp.toFixed(1) + ' °C';
  hum.textContent  = isNaN(d.hum)  ? 'N/A' : d.hum.toFixed(1) + ' %';
  f1Badge.textContent = 'Fan 1: ' + (d.fan1 ? 'ON' : 'OFF');
  f2Badge.textContent = 'Fan 2: ' + (d.fan2 ? 'ON' : 'OFF');
  vibBadge.textContent = 'Vib: ' + (d.vib ? 'ACTIVE' : 'OFF');
  f1Badge.className = 'pill ' + (d.fan1 ? 'on' : 'off');
  f2Badge.className = 'pill ' + (d.fan2 ? 'on' : 'off');
  vibBadge.className = 'pill ' + (d.vib ? 'on' : 'off');
  timerBadge.textContent = `Timers: F1 ${d.f1Rem}s | F2 ${d.f2Rem}s`;
}

async function loadConfig() {
  const r = await fetch('/api/config');
  const d = await r.json();
  linkFans.checked = d.linkFans;
  currentF1Mode = d.fan1Mode;
  currentF2Mode = d.fan2Mode;
  fanOnTemp.value = d.fanOnTemp;
  fanOffTemp.value = d.fanOffTemp;
  fanOnHum.value = d.fanOnHum;
  fanOffHum.value = d.fanOffHum;
  vibTempThreshold.value = d.vibTempThreshold;
  vibHumThreshold.value = d.vibHumThreshold;
  vibIntervalSec.value = d.vibIntervalSec;
  vibPulseCount.value = d.vibPulseCount;
  syncLabels();
}

loadConfig();
refreshStatus();
setInterval(refreshStatus, 1500);
</script>
</body>
</html>
)rawliteral";

void handleRoot() { server.send_P(200, "text/html", INDEX_HTML); }

void handleStatus() {
  unsigned long now = millis();
  String json = "{";
  json += "\"temp\":" + (isnan(currentTemp) ? String("NaN") : String(currentTemp, 2)) + ",";
  json += "\"hum\":"  + (isnan(currentHum)  ? String("NaN") : String(currentHum, 2))  + ",";
  json += "\"fan1\":" + String(fan1State ? "true" : "false") + ",";
  json += "\"fan2\":" + String(fan2State ? "true" : "false") + ",";
  json += "\"vib\":"  + String(vibState  ? "true" : "false") + ",";
  json += "\"test\":" + String(testActive ? "true" : "false") + ",";
  json += "\"f1Rem\":" + String(remainingSec(fan1TimerEndMs, now)) + ",";
  json += "\"f2Rem\":" + String(remainingSec(fan2TimerEndMs, now)) + ",";
  json += "\"extreme\":" + String(isExtremeCondition() ? "true" : "false");
  json += "}";
  server.send(200, "application/json", json);
}

int extractInt(const String& body, const char* key, int fallback) {
  String k = String("\"") + key + "\":";
  int idx = body.indexOf(k);
  if (idx < 0) return fallback;
  return body.substring(idx + k.length()).toInt();
}

float extractFloat(const String& body, const char* key, float fallback) {
  String k = String("\"") + key + "\":";
  int idx = body.indexOf(k);
  if (idx < 0) return fallback;
  return body.substring(idx + k.length()).toFloat();
}

bool extractBool(const String& body, const char* key, bool fallback) {
  String k = String("\"") + key + "\":";
  int idx = body.indexOf(k);
  if (idx < 0) return fallback;
  String sub = body.substring(idx + k.length(), idx + k.length() + 6);
  if (sub.indexOf("true") >= 0) return true;
  if (sub.indexOf("false") >= 0) return false;
  return fallback;
}

void handleTimer() {
  String body = server.arg("plain");
  int mins = constrain(extractInt(body, "minutes", 0), 0, 1440);
  unsigned long now = millis();
  unsigned long endMs = (mins > 0) ? (now + (unsigned long)mins * 60000UL) : 0;

  if (body.indexOf("\"target\":\"1\"") >= 0) {
    fan1TimerEndMs = endMs;
  } else if (body.indexOf("\"target\":\"2\"") >= 0) {
    fan2TimerEndMs = endMs;
  } else {
    fan1TimerEndMs = endMs;
    fan2TimerEndMs = endMs;
  }

  updateFans(now);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleTest() {
  String body = server.arg("plain");
  unsigned long now = millis();
  if (body.indexOf("stop") >= 0) {
    testActive = false;
    testStep = 0;
  } else {
    testActive = true;
    testStep = 0;
    testStepStartMs = now;
  }
  updateTestSequence(now);
  updateFans(now);
  updateVibrationPulse(now);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleGetConfig() {
  String json = "{";
  json += "\"linkFans\":" + String(linkFans ? "true" : "false") + ",";
  json += "\"fan1Mode\":" + String(fan1Mode) + ",";
  json += "\"fan2Mode\":" + String(fan2Mode) + ",";
  json += "\"fanOnTemp\":" + String(fanOnTemp, 2) + ",";
  json += "\"fanOffTemp\":" + String(fanOffTemp, 2) + ",";
  json += "\"fanOnHum\":" + String(fanOnHum, 2) + ",";
  json += "\"fanOffHum\":" + String(fanOffHum, 2) + ",";
  json += "\"vibTempThreshold\":" + String(vibTempThreshold, 2) + ",";
  json += "\"vibHumThreshold\":" + String(vibHumThreshold, 2) + ",";
  json += "\"vibIntervalSec\":" + String(vibIntervalSec) + ",";
  json += "\"vibPulseCount\":" + String(vibPulseCount);
  json += "}";
  server.send(200, "application/json", json);
}

void handlePostConfig() {
  String body = server.arg("plain");
  linkFans = extractBool(body, "linkFans", linkFans);
  fan1Mode = constrain(extractInt(body, "fan1Mode", fan1Mode), 0, 2);
  fan2Mode = constrain(extractInt(body, "fan2Mode", fan2Mode), 0, 2);

  fanOnTemp  = extractFloat(body, "fanOnTemp", fanOnTemp);
  fanOffTemp = extractFloat(body, "fanOffTemp", fanOffTemp);
  fanOnHum   = extractFloat(body, "fanOnHum", fanOnHum);
  fanOffHum  = extractFloat(body, "fanOffHum", fanOffHum);

  vibTempThreshold = extractFloat(body, "vibTempThreshold", vibTempThreshold);
  vibHumThreshold  = extractFloat(body, "vibHumThreshold", vibHumThreshold);
  vibIntervalSec   = max(10UL, (unsigned long)extractInt(body, "vibIntervalSec", vibIntervalSec));
  vibPulseCount    = constrain(extractInt(body, "vibPulseCount", vibPulseCount), 1, 20);

  saveSettings();
  updateFans(millis());
  server.send(200, "application/json", "{\"ok\":true}");
}

void setup() {
  Serial.begin(115200);
  pinMode(FAN1_PIN, OUTPUT);
  pinMode(FAN2_PIN, OUTPUT);
  pinMode(VIB_PIN, OUTPUT);

  loadSettings();
  writeOutput(FAN1_PIN, false);
  writeOutput(FAN2_PIN, false);
  writeOutput(VIB_PIN, false);

  Wire.begin(SDA_PIN, SCL_PIN);
  bmeOk = (bme.begin(0x76) || bme.begin(0x77));

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(AP_SSID, AP_PASS);

  dnsServer.start(DNS_PORT, "*", apIP);

  server.on("/", handleRoot);
  server.on("/api/status", handleStatus);
  server.on("/api/timer", HTTP_POST, handleTimer);
  server.on("/api/test", HTTP_POST, handleTest);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_POST, handlePostConfig);

  server.on("/generate_204", handleRoot);
  server.on("/hotspot-detect.html", handleRoot);
  server.on("/fwlink", handleRoot);
  server.onNotFound(handleRoot);

  server.begin();
  Serial.println("ThermalPad Slider UI started.");
}

void loop() {
  dnsServer.processNextRequest();
  server.handleClient();

  unsigned long now = millis();
  if (now - lastSensorMs >= 2000) {
    lastSensorMs = now;
    if (bmeOk) {
      currentTemp = bme.readTemperature();
      currentHum  = bme.readHumidity();
    }
  }

  updateTestSequence(now);
  updateFans(now);
  updateVibrationPulse(now);
}