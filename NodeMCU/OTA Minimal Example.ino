// Minimal example: a NodeMCU (ESP8266) that only has WiFi + a web server + OTA update.
// Copy the block between "OTA MODULE START" and "OTA MODULE END" into any board's sketch.
//
// Update steps for the user:
//   1. Change FW_VERSION.  2. Arduino IDE: Sketch > Export Compiled Binary.
//   3. Open the update page, choose <name>.ino.bin , press "Update code".
//
// Where is the update page?
//   * Home WiFi connected: http://<board IP>/   (the IP is printed on the Serial Monitor every 10 s)
//   * No home WiFi after 15 s: the board starts its own hotspot HOTSPOT_SSID.
//     Join it and open http://192.168.4.1/
//   While nobody is on the hotspot, the home WiFi is tried again every 30 s.

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

#define WIFI_SSID     "Hotspot name"
#define WIFI_PASS     "Password"

// Hotspot when the home WiFi is not available (password: at least 8 characters, change it)
#define HOTSPOT_SSID  "nodemcu-update"
#define HOTSPOT_PASS  "12345678"

ESP8266WebServer webServer(80);

// ======================= OTA MODULE START =======================
// Needs: ESP8266 core, an ESP8266WebServer called webServer.
// Per board, change BOARD_TAG and FW_VERSION, and fill in otaPauseOtherWork() / otaResumeOtherWork().
#include <Updater.h>

#define BOARD_TAG     "example-board"   // unique per kind of board: a .bin of another board is refused
#define FW_VERSION    "2026-12-25.1"    // change for every new version (shown on the update page)
#define OTA_HEADER    "X-Board"         // the update page sends it, other web sites cannot (keep as is)

#ifndef OTA_LOG
  #define OTA_LOG(...) Serial.printf(__VA_ARGS__)   // boards with their own log can define OTA_LOG first
#endif

// The tag is stored in every .bin of this board. Only the part before the version is compared.
const char OTA_MARK[] = "FWID:" BOARD_TAG ":" FW_VERSION;
const size_t OTA_MARK_COMPARE = sizeof("FWID:" BOARD_TAG ":") - 1;
const unsigned long OTA_QUIET_MS = 180000UL;     // resume normal work if no file comes in 3 min

String otaError;
bool otaStarted = false, otaAllowed = false, otaMarkFound = false;
size_t otaMarkPos = 0;
bool otaQuiet = false, otaRestartPending = false;
unsigned long otaQuietAt = 0, otaRestartAt = 0;

void otaPauseOtherWork();                        // defined by the board, see below
void otaResumeOtherWork();

// True while an update is being prepared or received: the board should skip heavy work
// (cloud connections, HTTPS requests, WiFi scans).
bool otaBusy() { return otaQuiet || otaRestartPending; }

uint32_t otaFreeSpace() { return (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000; }

void otaStartQuiet() {
  otaQuietAt = millis();
  if (otaQuiet) return;
  otaQuiet = true;
  otaPauseOtherWork();
  OTA_LOG("[Update]: Getting ready, other work paused. Free memory %u\r\n", (unsigned int)ESP.getFreeHeap());
}

void otaEndQuiet(const char *why) {
  if (!otaQuiet) return;
  otaQuiet = false;
  OTA_LOG("[Update]: %s, normal work resumes\r\n", why);
  otaResumeOtherWork();
}

const char OTA_PAGE[] PROGMEM = R"otapage(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Code update</title><link rel="icon" href="data:,">
<style>
*{box-sizing:border-box}
body{margin:0;background:#033a57;color:#fff;font-family:system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif}
.wrap{max-width:480px;margin:0 auto;padding:18px 16px 32px}
h1{text-align:center;font-size:24px;margin:6px 0 16px}
.card{background:#033f63;border-radius:8px;overflow:hidden;box-shadow:0 2px 6px rgba(0,0,0,.25)}
.head{background:#0b5276;padding:14px 16px;font-weight:700;font-size:20px}
.note{margin:0;padding:12px 16px 4px;font-size:14px;line-height:1.45;color:#8db3cc}
.row{display:flex;justify-content:space-between;padding:11px 16px;font-size:15px;border-top:1px solid rgba(255,255,255,.08)}
.row span{color:#8db3cc}
input{width:100%;margin:8px 0;padding:8px;border:1px solid #2c6f93;border-radius:6px;background:#022c43;color:#fff;font:inherit;font-size:14px}
.pad{padding:4px 16px}
.bar{height:8px;margin:4px 16px 0;border-radius:4px;background:#022c43;overflow:hidden}
.bar i{display:block;height:100%;width:0;background:#0877c9;transition:width .2s}
.foot{display:flex;align-items:center;gap:12px;padding:12px 16px 16px}
.msg{flex:1;font-size:14px}
button{padding:10px 14px;border:0;border-radius:6px;background:#0877c9;color:#fff;font:inherit;font-size:15px;font-weight:600;cursor:pointer}
button:disabled{opacity:.5}
</style></head><body><div class="wrap">
<h1 id="title">CODE UPDATE</h1>
<div class="card">
<div class="head">NEW CODE</div>
<p class="note">In Arduino IDE: Sketch &gt; Export Compiled Binary. Then pick the <b>.ino.bin</b> file (not the .ino, .elf or .map). Keep the power on while it updates.</p>
<div class="row"><span>Board</span><b id="board">--</b></div>
<div class="row"><span>Code version now</span><b id="ver">--</b></div>
<div class="row"><span>Space for new code</span><b id="space">--</b></div>
<div class="pad"><input id="fw" type="file" accept=".bin,application/octet-stream" aria-label="New code (.bin file)"></div>
<div class="bar"><i id="bar"></i></div>
<div class="foot"><span class="msg" id="msg" role="status"></span><button id="go">Update code</button></div>
</div></div>
<script>
(function(){
var info=null,waiting=0,lostAt=0;
function $(i){return document.getElementById(i);}
function show(t){$('msg').textContent=t;}
function load(){return fetch('/api/ota-info',{cache:'no-store'}).then(function(r){return r.json();}).then(function(d){
  info=d;$('board').textContent=d.board;$('ver').textContent=d.ver;$('space').textContent=Math.round(d.space/1024)+' KB';return d;});}
// After an upload: wait until the board answers again with a short uptime (= it restarted)
function check(){
  load().then(function(d){
    if(d.upS<120){waiting=0;lostAt=0;$('bar').style.width='0';$('go').disabled=false;show('Update done, the board restarted. Version now: '+d.ver);}
    else if(lostAt&&Date.now()-lostAt>20000){waiting=0;lostAt=0;$('go').disabled=false;show('The update did not arrive, the old code is still running. Stay close to the board and try again.');}
    else setTimeout(check,1500);
  }).catch(function(){if(waiting)setTimeout(check,1500);});
}
$('go').onclick=function(){
  var f=$('fw').files[0];
  if(!f){show('Choose the .bin file first');return;}
  if(!/\.bin$/i.test(f.name)){show('This is not a .bin file. Use Sketch > Export Compiled Binary in Arduino IDE.');return;}
  if(!confirm('Update this board with "'+f.name+'"?\n\nKeep the power on. The board restarts when it is done, about 1 minute.'))return;
  $('go').disabled=true;show('Getting the board ready...');
  fetch('/api/update-prepare',{method:'POST',headers:{'X-Board':'1'}}).then(function(r){if(!r.ok)throw new Error('The board did not answer');return r.json();})
  .then(function(d){
    if(f.size>d.space)throw new Error('This .bin ('+Math.round(f.size/1024)+' KB) is bigger than the update space ('+Math.round(d.space/1024)+' KB). In Arduino IDE choose Tools > Flash Size: 4MB (FS:2MB OTA:~1019KB), upload once by USB, then try again.');
    return new Promise(function(ok){setTimeout(ok,1500);});
  }).then(function(){
    var x=new XMLHttpRequest(),fd=new FormData();
    fd.append('firmware',f,f.name);
    x.open('POST','/api/update');x.setRequestHeader('X-Board','1');x.timeout=180000;
    x.upload.onprogress=function(e){if(e.lengthComputable){var p=Math.round(e.loaded*100/e.total);$('bar').style.width=p+'%';show(p<100?'Sending '+p+' %':'Writing, please wait...');}};
    x.onload=function(){
      if(x.status===200){waiting=1;show('Written. The board is restarting...');setTimeout(check,4000);}
      else{$('go').disabled=false;$('bar').style.width='0';show((x.responseText||'Update failed')+' The old code is still running.');}
    };
    // The answer can get lost even when the update worked: ask the board
    x.onerror=x.ontimeout=function(){waiting=1;lostAt=Date.now();$('bar').style.width='0';show('Connection lost. Checking the board...');setTimeout(check,3000);};
    show('Sending 0 %');x.send(fd);
  }).catch(function(e){$('go').disabled=false;show(e instanceof TypeError?'No connection, try again':e.message);});
};
load().catch(function(){show('The board did not answer');});
})();
</script></body></html>)otapage";

bool otaIsOwnPage() {
  if (webServer.hasHeader(OTA_HEADER)) return true;
  webServer.send(403, "text/plain", "Forbidden");
  return false;
}

void otaHandlePage() {
  webServer.sendHeader("Cache-Control", "no-cache");
  webServer.send_P(200, "text/html", OTA_PAGE);
}

void otaHandleInfo() {
  char body[120];
  snprintf_P(body, sizeof(body), PSTR("{\"board\":\"%s\",\"ver\":\"%s\",\"upS\":%lu,\"space\":%u}"),
             BOARD_TAG, FW_VERSION, (unsigned long)(millis() / 1000UL), (unsigned int)otaFreeSpace());
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.send(200, "application/json", body);
}

// The page calls this before it sends the file: frees memory, tells how much space there is
void otaHandlePrepare() {
  if (!otaIsOwnPage()) return;
  otaStartQuiet();
  char body[64];
  snprintf_P(body, sizeof(body), PSTR("{\"space\":%u,\"heap\":%u}"), (unsigned int)otaFreeSpace(), (unsigned int)ESP.getFreeHeap());
  webServer.send(200, "application/json", body);
}

// Gets the .bin piece by piece and writes it to the free part of the flash.
// The new code is only started when the whole file is written and checked.
void otaHandleUpload() {
  HTTPUpload &upload = webServer.upload();
  if (upload.status == UPLOAD_FILE_START) {
    otaStarted = true;
    otaError = "";
    otaMarkFound = false;
    otaMarkPos = 0;
    otaAllowed = webServer.hasHeader(OTA_HEADER);
    if (!otaAllowed) return;
    otaStartQuiet();
    OTA_LOG("[Update]: Receiving %s, free memory %u\r\n", upload.filename.c_str(), (unsigned int)ESP.getFreeHeap());
    if (!Update.begin(otaFreeSpace())) otaError = "Not enough free space for the new code.";
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!otaAllowed || otaError.length()) return;
    if (upload.totalSize == 0 && upload.currentSize > 0 && upload.buf[0] != 0xE9) {
      otaError = "This is not a .bin file for this board. Use Sketch > Export Compiled Binary.";
      Update.end(false);                         // cancel, nothing is changed
      return;
    }
    for (size_t i = 0; i < upload.currentSize && !otaMarkFound; i++) {
      char c = (char)upload.buf[i];
      otaMarkPos = (c == OTA_MARK[otaMarkPos]) ? otaMarkPos + 1 : (c == OTA_MARK[0] ? 1 : 0);
      if (otaMarkPos == OTA_MARK_COMPARE) otaMarkFound = true;
    }
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
      otaError = "Writing the new code failed.";
      Update.end(false);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (!otaAllowed || otaError.length()) return;
    if (!otaMarkFound) {
      otaError = "This .bin is not code for this board (" BOARD_TAG "). Nothing was changed.";
      Update.end(false);
      return;
    }
    if (Update.end(true)) {
      OTA_LOG("[Update]: New code written (%u bytes)\r\n", (unsigned int)upload.totalSize);
    } else {
      otaError = "The new code could not be checked: " + Update.getErrorString();
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (otaAllowed && !otaError.length()) Update.end(false);
    otaError = "The upload stopped.";
  }
  yield();
}

// Called when the upload is complete: answers the page, then restarts with the new code
void otaHandleDone() {
  bool started = otaStarted, allowed = otaAllowed;
  otaStarted = otaAllowed = false;
  if (!started) {
    webServer.send(400, "text/plain", "No file was received.");
    return;
  }
  if (!allowed) {
    webServer.send(403, "text/plain", "Forbidden");
    return;
  }
  if (otaError.length()) {
    OTA_LOG("[Update]: FAILED, %s\r\n", otaError.c_str());
    webServer.send(400, "text/plain", otaError);
    otaEndQuiet("Update failed");
    return;
  }
  webServer.send(200, "text/plain", "OK");
  OTA_LOG("[Update]: Restarting with the new code...\r\n");
  otaRestartPending = true;
  otaRestartAt = millis();
}

// Call in setup(), after the board's own webServer.on(...) lines and before webServer.begin().
// The web server keeps only ONE list of headers to read. If the board's own page also checks a
// header (for example "X-Pump"), pass its name here and remove the board's own collectHeaders().
// Otherwise call otaSetup(nullptr). (No default value: Arduino IDE would reject it.)
void otaSetup(const char *boardHeader) {
  webServer.on("/update", HTTP_GET, otaHandlePage);
  webServer.on("/api/ota-info", HTTP_GET, otaHandleInfo);
  webServer.on("/api/update-prepare", HTTP_POST, otaHandlePrepare);
  webServer.on("/api/update", HTTP_POST, otaHandleDone, otaHandleUpload);
  static const char *headers[2];
  headers[0] = OTA_HEADER;
  headers[1] = boardHeader;
  bool two = boardHeader != nullptr && strcmp(boardHeader, OTA_HEADER) != 0;
  webServer.collectHeaders(headers, (size_t)(two ? 2 : 1));
  OTA_LOG("[Board]: %s, code version %s\r\n", BOARD_TAG, FW_VERSION);
}

// Call in loop(), after webServer.handleClient().
void otaLoop() {
  if (otaQuiet && !otaRestartPending && !otaStarted && millis() - otaQuietAt >= OTA_QUIET_MS) {
    otaEndQuiet("No update came");
  }
  if (otaRestartPending && millis() - otaRestartAt >= 1500UL) {
    ESP.restart();                               // the page gets its answer first
  }
}
// ======================== OTA MODULE END ========================

// ---- Board-specific hooks: what this board pauses during an update ----
// This example board does nothing else, so there is nothing to pause.
// Examples for other boards are in the README, section 4.
void otaPauseOtherWork() {}
void otaResumeOtherWork() {}

// ---- WiFi: home WiFi, or the board's own hotspot when it is not available ----
bool hotspotOn = false, joining = true;
unsigned long joinStartedAt = 0, lastTryAt = 0, lastInfoAt = 0;

void startJoin() {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  joining = true;
  joinStartedAt = millis();
  Serial.printf("[WiFi]: Connecting to %s\r\n", WIFI_SSID);
}

void startHotspot() {
  WiFi.setAutoReconnect(false);                 // a radio hunting for the home WiFi disturbs the hotspot
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  hotspotOn = WiFi.softAP(HOTSPOT_SSID, HOTSPOT_PASS);
  lastTryAt = millis();
  Serial.printf("[Hotspot]: %s. Join \"%s\" and open http://192.168.4.1/\r\n",
                hotspotOn ? "On" : "Could not start", HOTSPOT_SSID);
}

void handleWifi() {
  bool connected = WiFi.status() == WL_CONNECTED;

  if (joining) {
    if (connected) {
      joining = false;
      WiFi.setAutoReconnect(true);
      Serial.printf("[WiFi]: Connected. Update page: http://%s/\r\n", WiFi.localIP().toString().c_str());
      if (hotspotOn && !otaBusy()) {
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);
        hotspotOn = false;
        Serial.printf("[Hotspot]: Off\r\n");
      }
    } else if (millis() - joinStartedAt >= 15000UL) {
      joining = false;
      Serial.printf("[WiFi]: %s not available\r\n", WIFI_SSID);
      if (!hotspotOn) startHotspot();
      else { WiFi.disconnect(); lastTryAt = millis(); }
    }
  } else if (!connected && !hotspotOn) {
    joinStartedAt = millis();                   // home WiFi lost: wait for it, then the hotspot
    joining = true;
  } else if (hotspotOn && !otaBusy() && WiFi.softAPgetStationNum() == 0 &&
             millis() - lastTryAt >= 30000UL) {
    startJoin();                                // nobody on the hotspot: try the home WiFi again
  }

  if (millis() - lastInfoAt >= 10000UL) {       // so the address can always be found
    lastInfoAt = millis();
    if (connected) Serial.printf("[Info]: Update page http://%s/  (version %s)\r\n", WiFi.localIP().toString().c_str(), FW_VERSION);
    if (hotspotOn) Serial.printf("[Info]: Hotspot \"%s\" on, update page http://192.168.4.1/\r\n", HOTSPOT_SSID);
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("\r\n\r\n");
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  startJoin();
  webServer.on("/", HTTP_GET, otaHandlePage);   // this board has no other page: open the update page
  otaSetup(nullptr);
  webServer.begin();
}

void loop() {
  webServer.handleClient();
  otaLoop();
  if (!otaBusy()) handleWifi();                 // no WiFi changes while an update comes in
  // if (!otaBusy()) { ...the board's own heavy work: cloud, HTTPS, sensors that block... }
  delay(1);
}
