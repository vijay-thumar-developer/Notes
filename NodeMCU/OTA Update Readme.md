# OTA code update over WiFi for any NodeMCU (ESP8266)

A reusable, tested block that lets any ESP8266 / NodeMCU board update its own code from a web
page, without a USB cable. It doesn't need relays, sensors, SinricPro or an existing web page:
the block brings its own update page at `http://<board IP>/update`.

First built on the motion board (December 2026), where it now works reliably. This README
describes the general version. The full working example is `ota_minimal_example.ino`.

> **For Claude, when this README is given as context for a new board:**
> 1. Copy the block from section 6 unchanged into the new sketch.
> 2. Set `BOARD_TAG` (unique per kind of board) and `FW_VERSION`.
> 3. Write `otaPauseOtherWork()` / `otaResumeOtherWork()` for what that board does (section 5).
> 4. Call `otaSetup(...)` in `setup()` and `otaLoop()` in `loop()`, and skip heavy work while `otaBusy()`.
> 5. Keep every precaution in section 8. Each one fixed a real failure.
> 6. Test with the checklist in section 10.

---

## 1. What the user does to update a board

1. Change `FW_VERSION` at the top of the sketch (for example `2026-12-26.1`).
2. Arduino IDE: **Sketch → Export Compiled Binary**.
3. The sketch folder (or its `build` folder) now has three files:
   - `<name>.ino.bin` → **upload this one**
   - `<name>.ino.elf`, `<name>.ino.map` → for debugging only, ignore
4. Open `http://<board IP>/update` (or `http://192.168.4.1/update` if the board has its own hotspot).
5. Choose the `.ino.bin`, press **Update code**, confirm.
6. The page shows the progress, then "Update done, the board restarted. Version now: …".

The board can't use the `.ino` file: it has no compiler, so it can only flash the compiled `.bin`.

---

## 2. One-time setup per board

- Arduino IDE → **Tools → Flash Size → `4MB (FS:2MB OTA:~1019KB)`** (NodeMCU 1.0).
  This leaves about 1 MB for the new code while the old code still runs.
  Use the same setting for the USB upload **and** for every exported `.bin`.
- Upload the first version that has this block **by USB once**. After that, use the page.

---

## 3. How it works

```
Update page (/update)                   Board
---------------------                   -----
GET /api/ota-info  ───────────────────► {board, ver, upS (uptime), space}
Check: file chosen, name ends .bin
POST /api/update-prepare  ────────────► otaPauseOtherWork() (frees memory, stops scans),
                                        reply {space, heap}
Check: file size <= space, wait 1.5 s
POST /api/update (multipart) ─────────► per 2 KB piece:
  progress bar                            1st byte must be 0xE9 (ESP8266 image)
                                          look for "FWID:<BOARD_TAG>:" in the file
                                          write to the free flash area
                                        at the end:
                                          tag missing → cancel, old code stays
                                          Update.end(true) → new code boots next
                                        reply 200, restart 1.5 s later
Ask /api/ota-info again:
  uptime < 120 s → "Update done", new version shown
Connection lost? → ask the board: if it restarted, it worked;
                   otherwise "old code is still running"
No file within 3 min after prepare → otaResumeOtherWork()
```

If anything fails before `Update.end(true)`, the old code keeps running and nothing is lost.

---

## 4. Adding it to a new board

1. Paste the block from section 6 into the sketch, **below** `ESP8266WebServer webServer(80);`
   (the block uses that name; rename inside the block if the board uses another one).
2. Set `BOARD_TAG` and `FW_VERSION`.
3. Write the two hooks (section 5). With nothing to pause, leave them empty.
4. In `setup()`: after the board's own `webServer.on(...)` lines and before `webServer.begin()`:
   ```cpp
   otaSetup(nullptr);          // or otaSetup("X-Pump") if the board's page checks its own header
   ```
   The web server keeps only **one** list of headers to read. If the board already calls
   `webServer.collectHeaders(...)`, delete that call and pass its header name to `otaSetup()`.
5. In `loop()`:
   ```cpp
   webServer.handleClient();
   otaLoop();
   if (!otaBusy()) {
     // the board's heavy work: SinricPro.handle(), HTTPS requests, WiFi scans, slow sensors
   }
   ```
6. Optional: put a link to `/update` on the board's own page, or add `ver` to its status JSON.
7. Upload by USB once, then test (section 10).

Board without any web server yet: copy `ota_minimal_example.ino`, it's the complete minimum.

---

## 5. The two hooks: what to pause during an update

The ESP8266 has very little free memory (often 20 to 40 KB). The upload needs some of it, plus a
quiet radio. `otaPauseOtherWork()` runs when the page says an update is coming;
`otaResumeOtherWork()` runs if it fails or no file arrives within 3 minutes. After a successful
update the board restarts, so nothing needs resuming.

| The board has… | In `otaPauseOtherWork()` | In `otaResumeOtherWork()` | Also |
|---|---|---|---|
| SinricPro (or any secure websocket / MQTT over TLS) | `SinricPro.stop();` | `if (WiFi.status() == WL_CONNECTED) SinricPro.begin(APP_KEY, APP_SECRET);` | Call `SinricPro.handle()` only when `!otaBusy()`. `stop()` needs a new `begin()`. **This was the cause of every failed upload on the motion board.** |
| HTTPS requests (`WiFiClientSecure`, for example reading a level from an API) | nothing | nothing | Skip them while `otaBusy()`: each one needs about 20 KB. |
| Its own hotspot that searches for home WiFi | stop a running scan: `WiFi.scanDelete();` and go back to the "hotspot" state | nothing | Don't start a scan while `otaBusy()`. A scan changes the radio channel and drops the upload. |
| A page that refreshes itself every second | nothing | nothing | Stop the polling while uploading (the `/update` page doesn't poll during the upload). |
| Outputs that must not stay on unattended (motor, pump, heater) | switch them **off** | nothing | The board restarts after the update, and outputs go to their power-on state. Make sure that is OFF (set the pin level before `pinMode`). |
| Outputs that may stay as they are (lights) | nothing | nothing | Expect them to switch off at the restart. |
| Slow, blocking code (long `delay()`, `pulseIn` loops) | nothing | nothing | Keep it short or skip it while `otaBusy()`. The upload only moves while `webServer.handleClient()` runs. |
| Settings in EEPROM | nothing | nothing | They survive an update. If the settings struct changes, store its size and give new fields their defaults. |

Example (motion board: SinricPro + hotspot):

```cpp
void otaPauseOtherWork() {
  SinricPro.stop();                             // frees the memory of the secure connection
  if (netState == NET_HOTSPOT_SCANNING) {       // a WiFi search changes channel: stop it
    WiFi.scanDelete();
    netState = NET_HOTSPOT;
    netStateMs = millis();
    lastWifiCheckMs = millis();
  }
}

void otaResumeOtherWork() {
  if (netState == NET_ONLINE) SinricPro.begin(APP_KEY, APP_SECRET);
}
// loop(): if (netState == NET_ONLINE && !otaBusy()) SinricPro.handle();
// handleNetwork(), case NET_HOTSPOT: if (otaBusy()) break;
```

Example (a board with a pump or motor):

```cpp
void otaPauseOtherWork() {
  setPump(false, "code update");                // never leave a motor on during an update
}
void otaResumeOtherWork() {}
```

---

## 6. The block to copy

Tested in a simulation of the board and web server (right file accepted, another board's file,
a non-`.bin` file, aborted upload, missing header), and the page in a browser.

```cpp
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
```

---

## 7. Logging

The block prints with `Serial.printf`. A board with its own log (for example a live log on its
page) can send the update lines there too, by defining `OTA_LOG` **before** the block:

```cpp
#define OTA_LOG(...) myLogFunction(__VA_ARGS__)
```

Lines to look for: `[Update]: Getting ready, … Free memory N`, `[Update]: Receiving …`,
`[Update]: New code written`, `[Update]: FAILED, …`.

---

## 8. Precautions and why (keep all of these)

| # | Precaution | Why |
|---|---|---|
| 1 | Pause memory-heavy work (secure connections, HTTPS) during the update | On the motion board, **every upload failed with "Connection lost during the update"** until SinricPro was paused. |
| 2 | No WiFi scans during the update | A scan changes the radio channel and drops the upload. |
| 3 | Board tag check (`FWID:<BOARD_TAG>:`) | Stops flashing another board's `.bin` by mistake. The tag is a string the code uses, so it is always in the `.bin`. |
| 4 | First-byte check (`0xE9`) | Rejects `.ino`, `.elf`, `.map` and other files at once. |
| 5 | Space check before sending | Gives a clear Flash Size message instead of a failed upload. |
| 6 | Cancel with `Update.end(false)` on any problem | Throws away the partly written code. Only `Update.end(true)` after a complete, checked file switches to the new code. |
| 7 | Restart 1.5 s after replying, not inside the handler | The page needs the "OK" first. |
| 8 | After a lost connection, ask the board (uptime < 120 s means it restarted) | The reply can get lost even when the update worked. |
| 9 | `X-Board` header on every POST, and `collectHeaders` with it | Other web sites open in the same browser can't post an update. Without `collectHeaders`, `hasHeader()` is always false. Only one header list exists per web server. |
| 10 | Same Flash Size for the USB upload and exported `.bin`s: `4MB (FS:2MB OTA:~1019KB)` | A smaller OTA area leaves no room for the new code. |
| 11 | First OTA version goes by USB | A board can only update itself once it runs code that has this block. |
| 12 | Change `FW_VERSION` every time | The only way to see on the page that the new code is running. |
| 13 | Keep the power on during an update | A power cut while writing is the one case that needs USB to recover. |
| 14 | Strong WiFi and hotspot passwords (not `12345678`) | Anyone on the same network can upload code to the board. |
| 15 | No default values in function parameters, types above the first function | Arduino IDE adds function declarations at the top of the sketch. A default value is then given twice ("default argument given for parameter") and a type used in a parameter before it is defined gives "'X' has not been declared". |
| 16 | Outputs that must not run unattended go OFF in the pause hook and at power-on | The board restarts during the update. |

---

## 9. Troubleshooting

| What you see | Cause and fix |
|---|---|
| "Connection lost during the update" every time | Memory or radio: check the pause hook (section 5). Look at the free memory in the `[Update]` log line. Stay close to the board. |
| "This .bin (… KB) is bigger than the update space" | Tools → Flash Size → `4MB (FS:2MB OTA:~1019KB)`, upload once by USB. |
| "This is not a .bin file for this board" | You chose the `.elf`, `.map` or `.ino`. Use `<name>.ino.bin`. |
| "This .bin is not code for this board (…)" | Another board's `.bin`, or `BOARD_TAG` was changed. |
| "Forbidden" | The header list was replaced: the board calls `collectHeaders()` itself. Pass its header to `otaSetup()` instead. |
| "Update done" but the version is the same | `FW_VERSION` wasn't changed before exporting. |
| Board doesn't come back | Wait 1 minute. Still nothing (power cut while writing): upload by USB. |
| Page can't be found | Check the IP in the Serial Monitor. If the board has a hotspot, join it and open `http://192.168.4.1/update`. |

---

## 10. Test checklist for each new board

- [ ] Flash Size `4MB (FS:2MB OTA:~1019KB)`, first upload by USB.
- [ ] `/update` shows the board tag, version and about 1000 KB of space.
- [ ] Right `.ino.bin` with a new `FW_VERSION` → "Update done", new version shown.
- [ ] `.elf` file → refused.
- [ ] Another board's `.bin` → refused, old code keeps running.
- [ ] The board's own work (cloud, sensors, outputs) works again after a refused update.
- [ ] Outputs are OFF after the restart if they must not run unattended.
- [ ] On the board's hotspot too, if it has one.
- [ ] WiFi and hotspot passwords are not `12345678`.

---

## 11. Boards in this house (December 2026)

| Board | OTA | BOARD_TAG | Notes |
|---|---|---|---|
| Motion board (PIR, 2 relays, SinricPro, hotspot `pirbord`) | **Yes** (built in, same logic) | `motion-board` | Its page has its own update card instead of `/update`. |
| Pump board (2 relays, tank level via SinricPro API, hotspot `pumpbord`) | Not yet | suggest `pump-board` | Pause SinricPro and skip the HTTPS level reads during an update; switch the pump OFF in the pause hook. Its page uses the header `X-Pump`: call `otaSetup("X-Pump")`. |
| Water tank board (HC-SR04, SinricPro, hotspot `WaterTank`) | Not yet | suggest `tank-board` | Pause SinricPro and the hotspot scan. Its page uses `X-Tank`: call `otaSetup("X-Tank")`. |
