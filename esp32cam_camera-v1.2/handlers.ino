// ============================================================
// HTTP HANDLERS
// ============================================================


#include "esp_system.h"

// ============================================================
// DIAGNOSTICS
// ============================================================

static const char* DIAG_BUILD = "DIAG-2026-08-17-A";
static String diagRamLog;

void diagAdd(const String& msg) {
  String line = "[" + String(millis()) + " ms] " + msg + "\n";
  Serial.print(line);

  // Keep a bounded in-RAM log so diagnostics do not depend on the SD card.
  if (diagRamLog.length() + line.length() > 8000) {
    int cut = diagRamLog.indexOf('\n', 2000);
    if (cut >= 0) diagRamLog.remove(0, cut + 1);
    else diagRamLog.remove(0, 2000);
  }
  diagRamLog += line;
}

const char* diagResetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_UNKNOWN:   return "UNKNOWN";
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXTERNAL";
    case ESP_RST_SW:        return "SOFTWARE";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "OTHER";
  }
}

static const char DIAG_HTML[] PROGMEM = R"rawliteral(
<!doctype html>
<html>
<head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Charm-Cam Diagnostics</title>
<style>
body{font-family:monospace;background:#111;color:#eee;margin:18px;max-width:900px}
h1{font-size:20px} .ok{color:#7ee787}.bad{color:#ff7b72}.muted{color:#999}
.box{border:1px solid #555;padding:12px;margin:12px 0;border-radius:6px}
button,a.btn{font:inherit;background:#222;color:#eee;border:1px solid #777;padding:8px 10px;margin:3px;text-decoration:none;display:inline-block;border-radius:4px}
pre{white-space:pre-wrap;word-break:break-word;background:#000;padding:10px;min-height:100px;max-height:420px;overflow:auto}
</style>
</head>
<body>
<h1>Charm-Cam diagnostics</h1>
<div class="box">
  <div><b>Build:</b> <span id="build">...</span></div>
  <div><b>Heartbeat:</b> <span id="heartbeat">waiting...</span></div>
  <div><b>Uptime:</b> <span id="uptime">...</span></div>
  <div><b>Reset reason:</b> <span id="reset">...</span></div>
  <div><b>Heap:</b> <span id="heap">...</span></div>
  <div><b>PSRAM:</b> <span id="psram">...</span></div>
  <div><b>SD:</b> <span id="sd">...</span></div>
  <div><b>Wi-Fi clients:</b> <span id="stations">...</span></div>
  <div><b>Failed heartbeats:</b> <span id="fails">0</span></div>
</div>
<div class="box">
  <button onclick="runTest('/diag/sdtest')">Run SD test</button>
  <button onclick="runTest('/diag/cameratest')">Run camera-only test</button>
  <a class="btn" href="/diag/sdlog" target="_blank">Open SD capture log</a>
  <button onclick="clearSDLog()">Clear SD capture log</button>
  <button onclick="clearRamLog()">Clear RAM log</button>
  <a class="btn" href="/">Back to camera</a>
  <pre id="result">Test results appear here.</pre>
</div>
<div class="box">
  <b>RAM event log</b>
  <pre id="ramlog">Loading...</pre>
</div>
<script>
let failCount=0;
async function timedFetch(url,opts={}){
  const c=new AbortController();
  const t=setTimeout(()=>c.abort(),1800);
  try{
    const r=await fetch(url,{...opts,cache:'no-store',signal:c.signal});
    const text=await r.text();
    return {ok:r.ok,status:r.status,text};
  } finally { clearTimeout(t); }
}
async function heartbeat(){
  try{
    const r=await timedFetch('/diag/status');
    if(!r.ok) throw new Error('HTTP '+r.status);
    const s=JSON.parse(r.text);
    document.getElementById('build').textContent=s.build;
    document.getElementById('uptime').textContent=(s.uptime_ms/1000).toFixed(1)+' s';
    document.getElementById('reset').textContent=s.reset+' ('+s.reset_code+')';
    document.getElementById('heap').textContent=s.heap;
    document.getElementById('psram').textContent=s.psram;
    document.getElementById('sd').textContent=s.sd?'OK':'NOT OK';
    document.getElementById('stations').textContent=s.stations;
    const h=document.getElementById('heartbeat');
    h.textContent='OK '+new Date().toLocaleTimeString(); h.className='ok';
  }catch(e){
    failCount++;
    const h=document.getElementById('heartbeat');
    h.textContent='NO RESPONSE: '+e.message; h.className='bad';
  }
  document.getElementById('fails').textContent=failCount;
}
async function refreshLog(){
  try{
    const r=await timedFetch('/diag/ramlog');
    if(r.ok){ const p=document.getElementById('ramlog'); p.textContent=r.text; p.scrollTop=p.scrollHeight; }
  }catch(e){}
}
async function runTest(url){
  const out=document.getElementById('result'); out.textContent='Running...';
  try{ const r=await timedFetch(url,{method:'POST'}); out.textContent='HTTP '+r.status+'\n'+r.text; }
  catch(e){ out.textContent='NO RESPONSE: '+e.message; }
  refreshLog();
}
async function clearSDLog(){
  try{ const r=await timedFetch('/diag/sdlog/clear',{method:'POST'}); document.getElementById('result').textContent=r.text; }
  catch(e){ document.getElementById('result').textContent='NO RESPONSE: '+e.message; }
}
async function clearRamLog(){
  try{ await timedFetch('/diag/ramlog/clear',{method:'POST'}); refreshLog(); }
  catch(e){}
}
setInterval(heartbeat,1000);
setInterval(refreshLog,1500);
heartbeat(); refreshLog();
</script>
</body>
</html>
)rawliteral";

void handleDiagPage() {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html", DIAG_HTML);
}

void handleDiagStatus() {
  esp_reset_reason_t rr = esp_reset_reason();
  String resp = "{\"build\":\"" + String(DIAG_BUILD) + "\""
              + ",\"uptime_ms\":" + String(millis())
              + ",\"reset\":\"" + String(diagResetReasonName(rr)) + "\""
              + ",\"reset_code\":" + String((int)rr)
              + ",\"heap\":" + String(ESP.getFreeHeap())
              + ",\"psram\":" + String(ESP.getFreePsram())
              + ",\"sd\":" + String(sdCardOK ? "true" : "false")
              + ",\"stations\":" + String(WiFi.softAPgetStationNum()) + "}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", resp);
}

void handleDiagRamLog() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain", diagRamLog);
}

void handleDiagClearRamLog() {
  diagRamLog = "";
  diagAdd(String("RAM LOG CLEARED build=") + DIAG_BUILD);
  server.send(200, "text/plain", "RAM log cleared");
}

void handleDiagSDLog() {
  if (!sdCardOK) {
    server.send(503, "text/plain", "SD unavailable (sdCardOK=false)");
    return;
  }
  File file = SD_MMC.open("/debug.log", FILE_READ);
  if (!file) {
    server.send(404, "text/plain", "No /debug.log on SD card");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(file, "text/plain");
  file.close();
}

void handleDiagClearSDLog() {
  if (!sdCardOK) {
    server.send(503, "text/plain", "SD unavailable (sdCardOK=false)");
    return;
  }
  bool existed = SD_MMC.exists("/debug.log");
  bool ok = !existed || SD_MMC.remove("/debug.log");
  diagAdd(String("SD capture log clear: ") + (ok ? "OK" : "FAILED"));
  server.send(ok ? 200 : 500, "text/plain", ok ? "SD capture log cleared" : "Failed to clear SD capture log");
}

void handleDiagSDTest() {
  const char* path = "/__diag_test.txt";
  const char* payload = "CHARMCAM_SD_TEST_123456789";
  unsigned long t0 = millis();
  diagAdd("SD TEST START");

  if (!sdCardOK) {
    diagAdd("SD TEST FAIL: sdCardOK=false");
    server.send(503, "text/plain", "SD TEST FAIL\nsdCardOK=false");
    return;
  }

  if (SD_MMC.exists(path)) SD_MMC.remove(path);

  unsigned long tw0 = millis();
  File w = SD_MMC.open(path, FILE_WRITE);
  if (!w) {
    diagAdd("SD TEST FAIL: open for write");
    server.send(500, "text/plain", "SD TEST FAIL\nCould not open test file for writing");
    return;
  }
  size_t written = w.print(payload);
  w.flush();
  w.close();
  unsigned long writeMs = millis() - tw0;

  unsigned long tr0 = millis();
  File r = SD_MMC.open(path, FILE_READ);
  if (!r) {
    diagAdd("SD TEST FAIL: open for read");
    server.send(500, "text/plain", "SD TEST FAIL\nWrite succeeded but reopen for read failed");
    return;
  }
  String got = r.readString();
  r.close();
  unsigned long readMs = millis() - tr0;

  unsigned long td0 = millis();
  bool removed = SD_MMC.remove(path);
  bool stillExists = SD_MMC.exists(path);
  unsigned long deleteMs = millis() - td0;

  bool contentsOK = (got == payload);
  bool writeOK = (written == strlen(payload));
  bool deleteOK = removed && !stillExists;
  bool ok = writeOK && contentsOK && deleteOK;

  String report = String(ok ? "SD TEST PASS" : "SD TEST FAIL")
                + "\nwrite bytes=" + String(written) + "/" + String(strlen(payload))
                + " time=" + String(writeMs) + "ms"
                + "\nread match=" + String(contentsOK ? "yes" : "NO")
                + " time=" + String(readMs) + "ms"
                + "\ndelete returned=" + String(removed ? "true" : "false")
                + " exists_after=" + String(stillExists ? "true" : "false")
                + " time=" + String(deleteMs) + "ms"
                + "\ntotal=" + String(millis() - t0) + "ms";

  diagAdd(String(ok ? "SD TEST PASS" : "SD TEST FAIL")
          + " write=" + String(writeMs) + "ms read=" + String(readMs)
          + "ms delete=" + String(deleteMs) + "ms");
  server.send(ok ? 200 : 500, "text/plain", report);
}

void handleDiagCameraTest() {
  diagAdd("CAMERA-ONLY TEST START");
  unsigned long t0 = millis();
  camera_fb_t* fb = esp_camera_fb_get();
  unsigned long dt = millis() - t0;

  if (!fb) {
    diagAdd("CAMERA-ONLY TEST FAIL after " + String(dt) + "ms");
    server.send(500, "text/plain", "CAMERA TEST FAIL\nNo framebuffer after " + String(dt) + "ms");
    return;
  }

  size_t len = fb->len;
  int width = fb->width;
  int height = fb->height;
  int format = (int)fb->format;
  esp_camera_fb_return(fb);

  String report = "CAMERA TEST PASS\n"
                + String(width) + "x" + String(height)
                + "\nbytes=" + String(len)
                + "\nformat=" + String(format)
                + "\ntime=" + String(dt) + "ms";
  diagAdd("CAMERA-ONLY TEST PASS " + String(width) + "x" + String(height)
          + " bytes=" + String(len) + " time=" + String(dt) + "ms");
  server.send(200, "text/plain", report);
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleUpdatePage() {
  server.send_P(200, "text/html", OTA_HTML);
}

void handleUpdateUpload() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    Serial.printf("OTA update start: %s\n", upload.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Serial.printf("OTA begin failed, error=%d\n", Update.getError());
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
      Serial.printf("OTA write failed, error=%d\n", Update.getError());
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (Update.end(true)) {
      Serial.printf("OTA update success: %u bytes\n", upload.totalSize);
    } else {
      Serial.printf("OTA end failed, error=%d\n", Update.getError());
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    Update.end();
    Serial.println("OTA update aborted");
  }
  delay(0);
}

void handleCapture() {
  unsigned long t0 = millis();
  diagAdd("UI /capture START mode=" + String(digitalMode ? "digital" : "analog")
          + " frames=" + String(digitalMode ? photoCount : rollFrames));

  if (!digitalMode) {
    if (rollFilm == "") {
      diagAdd("UI /capture REJECT no_roll");
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"no_roll\"}");
      return;
    }
    if (rollDeveloped) {
      diagAdd("UI /capture REJECT developed");
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"developed\"}");
      return;
    }
    if (rollFrames >= ROLL_SIZE) {
      diagAdd("UI /capture REJECT full");
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"full\"}");
      return;
    }
  }

  String path = captureAndSave();
  unsigned long dt = millis() - t0;
  if (path.length() > 0) {
    int frames = digitalMode ? photoCount : rollFrames;
    int total  = digitalMode ? 0 : ROLL_SIZE;
    String mode = digitalMode ? "digital" : "analog";
    String resp = "{\"ok\":true,\"path\":\"" + path + "\",\"frames\":" + frames
                + ",\"total\":" + total + ",\"mode\":\"" + mode + "\"}";
    diagAdd("UI /capture OK path=" + path + " total_time=" + String(dt) + "ms");
    server.send(200, "application/json", resp);
  } else {
    diagAdd("UI /capture FAILED total_time=" + String(dt) + "ms");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"capture_failed\"}");
  }
}

void handleList() {
  if (!sdCardOK) { server.send(200, "application/json", "[]"); return; }
  String dirPath = "/photos";
  if (server.hasArg("dir")) {
    dirPath = "/photos/" + sanitizePath(server.arg("dir"));
  }
  File dir = SD_MMC.open(dirPath);
  String json = "[";
  bool first = true;
  if (dir) {
    File file = dir.openNextFile();
    while (file) {
      if (!file.isDirectory()) {
        if (!first) json += ",";
        json += "{\"name\":\"" + String(file.name()) + "\"}";
        first = false;
      }
      file = dir.openNextFile();
    }
  }
  json += "]";
  server.send(200, "application/json", json);
}

void handlePhoto() {
  if (!sdCardOK || !server.hasArg("name")) { server.send(404, "text/plain", "Not found"); return; }
  String name = sanitizePath(server.arg("name"));

  String path;
  if (server.hasArg("dir")) {
    path = "/photos/" + sanitizePath(server.arg("dir")) + "/" + name;
  } else {
    path = "/photos/" + name;
  }

  File file = SD_MMC.open(path, FILE_READ);
  if (!file) {
    path = "/roll/" + name;
    file = SD_MMC.open(path, FILE_READ);
  }
  if (!file) { server.send(404, "text/plain", "File not found"); return; }

  if (server.hasArg("dl"))
    server.sendHeader("Content-Disposition", "attachment; filename=" + name);
  server.streamFile(file, "image/jpeg");
  file.close();
}

void handleSetRoll() {
  if (digitalMode) { server.send(200, "application/json", "{\"ok\":true,\"digital\":true}"); return; }
  if (!server.hasArg("film")) { server.send(400, "application/json", "{\"ok\":false}"); return; }
  startRoll(server.arg("film"));
  Serial.printf("Film loaded: %s\n", rollFilm.c_str());
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleDevelop() {
  unsigned long t0 = millis();
  diagAdd("UI /develop START film=" + rollFilm + " frames=" + String(rollFrames));
  String rollDirName, developed, error;
  if (!developCurrentRoll(rollDirName, developed, error)) {
    diagAdd("UI /develop FAILED error=" + error + " time=" + String(millis() - t0) + "ms");
    server.send(error == "no_sd" ? 500 : 400, "application/json",
      "{\"ok\":false,\"error\":\"" + error + "\"}");
    return;
  }
  diagAdd("UI /develop OK dir=" + rollDirName + " time=" + String(millis() - t0) + "ms");
  server.send(200, "application/json",
    "{\"ok\":true,\"film\":\"" + rollFilm + "\",\"dir\":\"" + rollDirName
    + "\",\"photos\":" + developed + "}");
}

void handleStatus() {
  String lastDir = "";
  if (rollCount > 0 && rollDeveloped) {
    lastDir = "r" + String(rollCount < 10 ? "0" : "") + String(rollCount) + "_" + rollFilm;
  }
  String resp = "{\"film\":\"" + (digitalMode ? String("digital") : rollFilm)
              + "\",\"frames\":" + (digitalMode ? String(photoCount) : String(rollFrames))
              + ",\"total\":" + (digitalMode ? String(0) : String(ROLL_SIZE))
              + ",\"developed\":" + (digitalMode ? "false" : (rollDeveloped ? "true" : "false"))
              + ",\"rollCount\":" + rollCount
              + ",\"mode\":\"" + (digitalMode ? String("digital") : String("analog")) + "\""
              + ",\"lastDir\":\"" + lastDir + "\"}";
  server.send(200, "application/json", resp);
}

void handleSettingsGet() {
  String resp = "{\"mode\":\"" + String(digitalMode ? "digital" : "analog") + "\""              + ",\"flash\":" + (flashEnabled ? "true" : "false")              + ",\"ssid\":\"" + apSsid + "\""
              + ",\"password\":\"" + apPassword + "\"}";
  server.send(200, "application/json", resp);
}

void handleSettingsSave() {
  String newMode  = server.hasArg("mode")     ? server.arg("mode")     : String(digitalMode ? "digital" : "analog");
  String newSsid  = server.hasArg("ssid")     ? server.arg("ssid")     : apSsid;
  String newPass  = server.hasArg("password") ? server.arg("password") : apPassword;
  bool   newFlash = server.hasArg("flash")    ? (server.arg("flash") == "1" || server.arg("flash") == "true") : flashEnabled;
  newSsid.trim();
  newPass.trim();
  newMode.toLowerCase();

  if (newSsid.length() == 0 || newSsid.length() > 32) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad_ssid\"}");
    return;
  }
  if (!(newPass.length() == 0 || newPass.length() >= 8) || newPass.length() > 63) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad_password\"}");
    return;
  }

  bool changed = (digitalMode != (newMode == "digital")) || (apSsid != newSsid) || (apPassword != newPass);
  digitalMode  = (newMode == "digital");
  flashEnabled = newFlash;
  apSsid       = newSsid;
  apPassword   = newPass;
  saveAppSettings();

  server.send(200, "application/json", "{\"ok\":true,\"reboot\":" + String(changed ? "true" : "false") + "}");
  if (changed) {
    delay(500);
    ESP.restart();
  }
}

void handleDelete() {
  unsigned long t0 = millis();
  if (!sdCardOK || server.method() != HTTP_POST || !server.hasArg("type")) {
    diagAdd("UI /delete BAD REQUEST sd=" + String(sdCardOK ? "true" : "false"));
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad_request\"}");
    return;
  }

  String type = server.arg("type");
  String target = "type=" + type;
  if (server.hasArg("name")) target += " name=" + server.arg("name");
  if (server.hasArg("dir"))  target += " dir=" + server.arg("dir");
  diagAdd("UI /delete START " + target);

  bool ok = false;
  if (type == "photo" && server.hasArg("name")) {
    ok = deleteDevelopedPhoto(server.arg("name"), server.hasArg("dir") ? server.arg("dir") : String(""));
  } else if (type == "roll" && server.hasArg("dir")) {
    ok = deleteDevelopedRoll(server.arg("dir"));
  }

  if (!ok) {
    diagAdd("UI /delete FAILED " + target + " time=" + String(millis() - t0) + "ms");
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"delete_failed\"}");
    return;
  }

  diagAdd("UI /delete OK " + target + " time=" + String(millis() - t0) + "ms");
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleRename() {
  unsigned long t0 = millis();
  if (!sdCardOK || server.method() != HTTP_POST ||
      !server.hasArg("dir") || !server.hasArg("name")) {
    diagAdd("UI /rename BAD REQUEST");
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad_request\"}");
    return;
  }
  String oldDir  = server.arg("dir");
  String rawName = server.arg("name");

  // Build safe name: alphanumeric, underscore, hyphen; spaces become underscores
  String safeName = "";
  for (int i = 0; i < (int)rawName.length() && (int)safeName.length() < 31; i++) {
    char c = rawName.charAt(i);
    if (isAlphaNumeric(c) || c == '_' || c == '-') safeName += c;
    else if (c == ' ') safeName += '_';
  }
  safeName.toLowerCase();

  if (safeName.length() == 0) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad_name\"}");
    return;
  }
  diagAdd("UI /rename START dir=" + oldDir + " new=" + safeName);
  if (!renameRoll(oldDir, safeName)) {
    diagAdd("UI /rename FAILED time=" + String(millis() - t0) + "ms");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"rename_failed\"}");
    return;
  }
  diagAdd("UI /rename OK time=" + String(millis() - t0) + "ms");
  server.send(200, "application/json", "{\"ok\":true,\"newDir\":\"" + safeName + "\"}");
}

void handleRolls() {
  if (!sdCardOK) { server.send(200, "application/json", "[]"); return; }
  File root = SD_MMC.open("/photos");
  if (!root) { server.send(200, "application/json", "[]"); return; }

  String dirs[32];
  int nDirs = 0;
  File f = root.openNextFile();
  while (f && nDirs < 32) {
    if (f.isDirectory()) { dirs[nDirs++] = String(f.name()); }
    f = root.openNextFile();
  }
  root.close();

  String json = "[";
  for (int i = 0; i < nDirs; i++) {
    int count = 0;
    File sub = SD_MMC.open("/photos/" + dirs[i]);
    if (sub) {
      File sf = sub.openNextFile();
      while (sf) { count++; sf = sub.openNextFile(); }
      sub.close();
    }
    String filmId = dirs[i];
    int upos = dirs[i].indexOf('_');
    if (upos >= 0) filmId = dirs[i].substring(upos + 1);
    if (i > 0) json += ",";
    json += "{\"dir\":\"" + dirs[i] + "\",\"film\":\"" + filmId + "\",\"count\":" + String(count) + "}";
  }
  json += "]";
  server.send(200, "application/json", json);
}

void handleFilter() {
  sensor_t* s = esp_camera_sensor_get();
  if (!s) { server.send(500, "application/json", "{\"ok\":false}"); return; }

  if (server.hasArg("brightness")) s->set_brightness(s, server.arg("brightness").toInt());
  if (server.hasArg("saturation")) s->set_saturation(s, server.arg("saturation").toInt());
  if (server.hasArg("contrast"))   s->set_contrast(s,   server.arg("contrast").toInt());
  if (server.hasArg("effect"))     s->set_special_effect(s, server.arg("effect").toInt());

  server.send(200, "application/json", "{\"ok\":true}");
}

void handleNotFound() {
  server.send(404, "text/plain", "Not found");
}

// ============================================================
// ROUTE REGISTRATION
// ============================================================

void registerRoutes() {
  diagRamLog.reserve(8192);
  esp_reset_reason_t rr = esp_reset_reason();
  diagAdd(String("DIAGNOSTICS ACTIVE build=") + DIAG_BUILD
          + " reset=" + diagResetReasonName(rr)
          + " heap=" + String(ESP.getFreeHeap())
          + " psram=" + String(ESP.getFreePsram())
          + " sd=" + String(sdCardOK ? "true" : "false"));

  server.on("/debug", HTTP_GET, handleDiagPage);
  server.on("/diag/status", HTTP_GET, handleDiagStatus);
  server.on("/diag/ramlog", HTTP_GET, handleDiagRamLog);
  server.on("/diag/ramlog/clear", HTTP_POST, handleDiagClearRamLog);
  server.on("/diag/sdlog", HTTP_GET, handleDiagSDLog);
  server.on("/diag/sdlog/clear", HTTP_POST, handleDiagClearSDLog);
  server.on("/diag/sdtest", HTTP_POST, handleDiagSDTest);
  server.on("/diag/cameratest", HTTP_POST, handleDiagCameraTest);

  server.on("/",        handleRoot);
  server.on("/capture", handleCapture);
  server.on("/list",    handleList);
  server.on("/photo",   handlePhoto);
  server.on("/filter",  handleFilter);
  server.on("/setroll", handleSetRoll);
  server.on("/develop", handleDevelop);
  server.on("/status",  handleStatus);
  server.on("/settings", HTTP_GET, handleSettingsGet);
  server.on("/settings", HTTP_POST, handleSettingsSave);
  server.on("/delete", HTTP_POST, handleDelete);
  server.on("/rename", HTTP_POST, handleRename);
  server.on("/rolls",   handleRolls);
  server.on("/update", HTTP_GET, handleUpdatePage);
  server.on("/update", HTTP_POST,
    []() {
      bool ok = !Update.hasError();
      server.sendHeader("Connection", "close");
      String msg = ok ? "OK" : ("FAIL: Update error " + String(Update.getError())
                   + ". Check OTA partition scheme and upload only .ino.bin");
      server.send(ok ? 200 : 500, "text/plain", msg);
      delay(200);
      if (ok) ESP.restart();
    },
    handleUpdateUpload);
  server.onNotFound(handleNotFound);
}