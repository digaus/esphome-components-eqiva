"""Minimal stand-in for the ESPHome web_server (v3, js_include) to smoke-test eqiva-ui.js.

Serves the same index page ESPHome builds, /0.js, and /events (SSE) with example states
named like the entities the web UI expects (table N in eqiva-ui.js). POST requests are logged and answered 200;
"Read User Program" / "Save User Program" publish "<slot>: <program>" like the component;
"Read Log" / "Show Log" publish the "Lock Log" pages; setting the auto-relock mode publishes the select.
Set "fw": the first ping says "ota": true, POST /update takes a .bin (first byte 0xE9) and restarts the mock
device (streams closed, /events refused for 3 s, uptime from 0); "Firmware Update" loads from "Firmware URL"
with http_request log lines (a URL containing "fail" fails with a 404). Modes fwbusy / fwnolog: the upload is
refused as busy / the URL update writes no log lines.
Set "demo" (screenshots): no "Write timeout" warning in the log stream (it would show a toast), title "Front Door".
GET /delay?ms=<n> answers a 1x1 GIF after n ms: an <img> with it holds the page's load event (screenshot tools).
Usage: python3 -I web_ui/dev/mock_esp.py web_ui/eqiva-ui.js <port> <post log file> [stream seconds]
       [noread|slowsave|nolog|skippage|relockfail|dropfirst|unpaired|pairnoscan|fpmatch|fpfail|fwbusy|fwnolog]
       [+noshelly|+nomac|+minimal|+finger|+fw|+demo]
"""
import json
import sys
import threading
import time
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlparse

JS_PATH, PORT, LOG = sys.argv[1], int(sys.argv[2]), sys.argv[3]
INDEX = ('<!DOCTYPE html><html><head><meta charset=UTF-8><link rel=icon href=data:></head><body>'
         '<script type=module src=/0.js></script><esp-app></esp-app></body></html>')
UPTIME = 3 * 86400 + 4 * 3600
BOOT = [time.time() - UPTIME]   # a restart (firmware update) sets it to the end of the down time


def up():
    return max(0, int(time.time() - BOOT[0]))

STATES = [
    ("text_sensor/Lock State", "LOCKED", "LOCKED"),
    ("text_sensor/Low Battery", "false", "false"),
    ("text_sensor/Lock BLE State", "ESTABLISHED", "ESTABLISHED"),
    ("text_sensor/Current User ID", "3", "3"),
    ("text_sensor/ESP Rights", "ADMIN", "ADMIN"),
    ("text_sensor/Users", "0:Alex iPhone(A), 1:Robin(P), 2:Cleaning(T), 3:ESP Door(A), 6:Guest Card(B)", None),
    ("text_sensor/Auto-Relock Program", "22:00-06:00", None),
    ("sensor/Lock Status Uptime", UPTIME - 140, "x s"),
    ("sensor/Uptime Sensor", UPTIME, "x s"),
    ("binary_sensor/Status", False, "OFF"),
    ("sensor/Shelly Battery", 96, "96 %"),
    ("binary_sensor/Night Lock Active", False, "OFF"),
    ("switch/Night Lock", True, "ON"),
    ("time/Night Lock From", "22:00:00", "22:00:00"),
    ("time/Night Lock Until", "06:00:00", "06:00:00"),
    ("select/Auto-Relock Mode", "Program", "Program"),
    ("time/Auto-Relock From", "22:00:00", "22:00:00"),
    ("time/Auto-Relock Until", "06:00:00", "06:00:00"),
    ("text/Mac Address", "00:1A:22:12:34:56", None),
    ("number/User ID", "3", "3"),   # ESPHome sends number values as text
    ("text/User Key", "0123456789abcdef0123456789abcdef", None),
    ("text/Pairing Card Key", "", None),
    ("select/Close Direction", "Left", "Left"),
    ("select/Key Position", "Vertical", "Vertical"),
    ("select/Turns", "2", "2"),
    ("text_sensor/Mount Options", "LEFT,VERTICAL,2", None),
    ("text_sensor/User Program", "2: Tu,Fr 0800-1200", None),
    ("text/User Program Text", "", None),
    ("text_sensor/Lock Log", "1:2401010800AL;end", None),   # listing repeats only the last page
    ("text_sensor/Last Log Entry", "2026-12-12 18:30 ESP Door: unlock", None),
    ("text/Shelly MAC", "3C:2E:F5:12:34:56", None),
    ("number/Night Lock Delay", "30", "30"),
    ("switch/Log Auto Read", False, "OFF"),
    # administration inputs and buttons: ESPHome lists them too (buttons without a state)
    ("number/Admin User Slot", "0", "0"),
    ("text/New User Name", "", None),
    ("select/New User Rights", "Permanent", "Permanent"),
    ("switch/Confirm Remove User", False, "OFF"),
] + [("button/" + b, None, None) for b in (
    "Request Status", "Connect", "Disconnect", "Pair", "Save", "Refresh Users", "Rename User", "Set User Rights",
    "Remove User", "Refresh Auto-Relock Program", "Save Auto-Relock Program", "Read User Program", "Save User Program",
    "Read Log", "Show Log", "Reset Lock Connection")]

# Lock log, newest first: user/key/button/auto sources, refused (!), failed (x), one without date.
_now = datetime.now()
_st = lambda dt: dt.strftime("%y%m%d%H%M")
LOG_ENTRIES = [
    _st(_now - timedelta(minutes=5)) + "3U", _st(_now - timedelta(minutes=50)) + "KL",
    _st(_now - timedelta(hours=3)) + "0O", _st(_now - timedelta(days=1, hours=1)) + "AL",
    _st(_now - timedelta(days=1, hours=2)) + "2U!", _st(_now - timedelta(days=2)) + "BL",
    _st(_now - timedelta(days=3)) + "6Ux", _st(_now - timedelta(days=5)) + "0L",
    _st(_now - timedelta(days=9)) + "3U", "----------KL", _st(_now - timedelta(days=40)) + "AL",
    _st(_now - timedelta(days=60)) + "1U", _st(_now - timedelta(days=400)) + "0L",
]
LOG_PAGES = ["0:" + ",".join(LOG_ENTRIES[:10]), "1:" + ",".join(LOG_ENTRIES[10:]) + ";end"]


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/" or self.path.startswith("/#"):
            body = INDEX.encode()
            self.send_response(200); self.send_header("Content-Type", "text/html"); self.end_headers(); self.wfile.write(body)
        elif self.path.startswith("/delay"):   # dev tools: an <img src="/delay?ms=n"> holds the page's load event
            time.sleep(int(self.path.split("=")[1]) / 1000)
            self.send_response(200); self.send_header("Content-Type", "image/gif"); self.end_headers()
            self.wfile.write(b"GIF89a\x01\x00\x01\x00\x00\x00\x00;")
        elif self.path == "/0.js":
            body = open(JS_PATH, "rb").read()
            self.send_response(200); self.send_header("Content-Type", "text/javascript"); self.end_headers(); self.wfile.write(body)
        elif self.path == "/events":
            if time.time() < MOCK["down_until"]:   # restarting: no answer at all
                self.close_connection = True
                return
            gen = MOCK["gen"]
            self.send_response(200); self.send_header("Content-Type", "text/event-stream"); self.send_header("Cache-Control", "no-cache"); self.end_headers()
            cfg = {"title": "Front Door" if "demo" in SETS else "esphome-eqiva-fingerprint" if "finger" in SETS else "esphome-eqiva-lock", "comment": "", "ota": "fw" in SETS, "log": True, "lang": "en", "uptime": up()}
            self.wfile.write(f"event: ping\ndata: {json.dumps(cfg)}\n\n".encode())
            for ent_id, value, state in STATES:
                if ent_id == "text/Firmware URL":   # restore_value: kept across restarts
                    value = state = MOCK.get("fwurl", "")
                # like ESPHome's listing at connect (DETAIL_ALL): carries domain and name
                d = {"id": ent_id, "domain": ent_id.split("/", 1)[0], "name": ent_id.split("/", 1)[1],
                     "value": value, "state": state if state is not None else value}
                self.wfile.write(f"event: state\ndata: {json.dumps(d, ensure_ascii=False)}\n\n".encode())
            if "demo" not in SETS:   # demo (screenshots): no warning, it would show a toast
                self.wfile.write(b"event: log\ndata: \x1b[0;33m[W][eqiva_key_ble:975]: Write timeout, continuing with the next fragment\x1b[0m\n\n")
            self.wfile.flush()
            with LOCK:
                ACTIVE[0] += 1
            if MODE == "fpmatch":   # an unnamed finger (ID 5) is recognised 3 s after connecting
                threading.Timer(3.0, lambda: (self.publish("sensor/Fingerprint Last Finger ID", 5),
                                              self.publish("sensor/Fingerprint Last Confidence", 120),
                                              self.publish("text_sensor/Finger Event", "matched:5:120"))).start()
                threading.Timer(4.0, self.publish, ["text_sensor/Finger Event", "ready"]).start()
            try:
                for k in range(STREAM_SECONDS * 4):
                    time.sleep(0.25)
                    if MOCK["gen"] != gen:   # restarted: the connection drops
                        break
                    with LOCK:
                        pending, PENDING[:] = list(PENDING), []
                    for d in pending:   # state changes / log lines caused by POSTs (see do_POST)
                        if "__log" in d:
                            self.wfile.write(f"event: log\ndata: {d['__log']}\n\n".encode())
                        else:
                            self.wfile.write(f"event: state\ndata: {json.dumps(d, ensure_ascii=False)}\n\n".encode())
                    self.wfile.write(b"event: ping\ndata: \n\n")
                    if k % 40 == 39 and time.time() >= MOCK["busy_until"]:   # like ESPHome: uptime every 10 s, not while the loop is blocked
                        self.wfile.write(f"event: ping\ndata: {json.dumps({'uptime': up()})}\n\n".encode())
                    self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                with LOCK:
                    ACTIVE[0] -= 1
        else:
            self.send_response(404); self.end_headers()

    def publish(self, ent_id, text):
        with LOCK:
            if ACTIVE[0] > 0:   # like ESPHome: no buffering for a client that is not connected
                PENDING.append({"id": ent_id, "value": text, "state": text})

    def log(self, line):
        with LOCK:
            if ACTIVE[0] > 0:
                PENDING.append({"__log": line})

    def publish_users(self):
        text = ", ".join("%d:%s(%s)" % (k, n, r) for k, (n, r) in sorted(MOCK["users"].items()))
        self.publish("text_sensor/Users", text)

    def do_POST(self):
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(self.path + "\n")
        path = unquote(self.path)
        value = parse_qs(urlparse(self.path).query).get("value", [""])[0]
        if path == "/update":   # ota platform web_server: multipart upload, answer, restart 100 ms later
            body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
            data = body.split(b"\r\n\r\n", 1)[1] if b"\r\n\r\n" in body else b""
            ok = MODE != "fwbusy" and data[:1] == b"\xe9"
            msg = "Update Failed! Another update is in progress, retry later." if MODE == "fwbusy" else \
                "Update Successful!" if ok else "Update Failed!"
            with open(LOG, "a", encoding="utf-8") as f:
                f.write("  upload %d bytes -> %s\n" % (len(data), msg))
            self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Connection", "close")
            self.end_headers(); self.wfile.write(msg.encode())
            if ok:
                threading.Timer(0.1, restart).start()
            return
        # dropfirst: the first select set and the first "Show Log" press get no HTTP response at all
        # (browser: "Load failed") - the UI repeats only the set.
        kind = "set" if path.startswith("/select/") else "press" if path.startswith("/button/Show Log/press") else None
        if MODE == "dropfirst" and kind and kind not in MOCK["dropped"]:
            MOCK["dropped"].add(kind)
            self.close_connection = True
            return
        if path.startswith("/button/Read Log/press") or path.startswith("/button/Show Log/press"):
            pages = list(LOG_PAGES)
            if MODE == "skippage" and not MOCK["skipped"]:
                MOCK["skipped"] = True
                pages = pages[1:]          # like web_server coalescing: page 0 never arrives
            with LOCK:
                if MODE != "nolog" and ACTIVE[0] > 0:
                    PENDING.extend({"id": "text_sensor/Lock Log", "value": t, "state": t} for t in pages)
        elif path.startswith("/select/"):
            name = path.split("/")[2]
            option = parse_qs(urlparse(self.path).query).get("option", [""])[0]
            MOCK["selects"][name] = option
            # Auto-Relock Mode: like the select lambda after the status read (mode "relockfail": lock ignores it)
            if not (name == "Auto-Relock Mode" and MODE == "relockfail"):
                self.publish("select/" + name, option)
        elif path.startswith("/time/Auto-Relock "):
            MOCK["relock"][path.split("/")[2].split(" ")[1]] = value[:5]
        elif path.startswith("/button/Save Auto-Relock Program/press") and MODE != "relockfail":
            f, u = MOCK["relock"].get("From", "22:00"), MOCK["relock"].get("Until", "06:00")
            self.publish("text_sensor/Auto-Relock Program", "always" if f == u else f + "-" + ("24:00" if u == "00:00" else u))
        elif path.startswith("/button/Save/press") and MODE != "relockfail":   # Montage: read back from the lock
            sel = MOCK["selects"]
            self.publish("text_sensor/Mount Options", "%s,%s,%s" % (sel.get("Close Direction", "Left").upper(),
                         sel.get("Key Position", "Vertical").upper(), sel.get("Turns", "2")))
        elif path.startswith("/text/Pairing Card Key/set"):
            MOCK["card"] = value
        elif path.startswith("/button/Pair/press") and MODE in ("unpaired", "pairnoscan"):
            card = MOCK.get("card", "")
            mac = ":".join(card[1 + i:3 + i].upper() for i in range(0, 12, 2)) if len(card) >= 13 else ""
            self.log("[I][eqiva_key_ble:434]: Pairing with lock " + mac)
            self.publish("text_sensor/Lock BLE State", "IDLE")
            if MODE == "unpaired":   # found, connected, confirmed (on_pair_success) within ~3 s
                steps = [(0.8, lambda: self.log("[I][eqiva_ble:017]: Found Eqiva device (MAC: %s) (UUID): 0x1A00  (Name): KEY-BLE" % mac)),
                         (1.0, lambda: self.publish("text_sensor/Lock BLE State", "CONNECTING")),
                         (1.6, lambda: self.publish("text_sensor/Lock BLE State", "ESTABLISHED")),
                         (3.0, lambda: (self.publish("text/User Key", "a1b2c3d4e5f60718293a4b5c6d7e8f90"),
                                        self.publish("number/User ID", "4"), mac and self.publish("text/Mac Address", mac)))]
                for delay, fn in steps:
                    threading.Timer(delay, fn).start()
        elif path.startswith("/text/Firmware URL/set"):
            MOCK["fwurl"] = value
        elif path.startswith("/button/Firmware Update/press"):   # ota.http_request.flash: blocks the loop
            url = MOCK.get("fwurl", "")
            L = (lambda line: None) if MODE == "fwnolog" else self.log
            MOCK["busy_until"] = time.time() + 99
            def free():
                MOCK["busy_until"] = 0
            if not url:
                steps = [(0.1, lambda: L("\x1b[0;33m[W][main:290]: Firmware Update: enter the Firmware URL first (without .bin)\x1b[0m")), (0.2, free)]
            elif "fail" in url:
                steps = [(0.3, lambda: L("\x1b[0;32m[I][http_request.ota:274]: Connecting to: %s.md5\x1b[0m" % url)),
                         (1.0, lambda: L("\x1b[1;31m[E][http_request.idf:367]: HTTP Request failed; URL: %s.md5; Code: 404\x1b[0m" % url)),
                         (1.05, lambda: L("\x1b[1;31m[E][http_request.ota:277]: Failed to connect to MD5 URL\x1b[0m")), (1.1, free)]
            else:
                steps = [(0.3, lambda: L("\x1b[0;32m[I][http_request.ota:104]: Connecting to: %s.bin\x1b[0m" % url))]
                steps += [(0.4 + 0.7 * i, (lambda p=p: L("\x1b[0;36m[D][http_request.ota:181]: Progress: %0.1f%%\x1b[0m" % p)))
                          for i, p in enumerate((12.5, 37.5, 62.5, 87.5, 100.0))]
                steps += [(4.0, lambda: L("\x1b[0;32m[I][http_request.ota:216]: Update complete\x1b[0m")), (4.1, restart)]
            for delay, fn in steps:
                threading.Timer(delay, fn).start()
        elif path.startswith("/button/Reset Lock Connection/press"):
            for ent in ("text/Mac Address", "text/User Key", "text/Pairing Card Key"):
                self.publish(ent, "")
            self.publish("text_sensor/Lock BLE State", "IDLE")
        elif path.startswith("/number/Finger ID/set"):
            MOCK["fp_id"] = int(float(value))
        elif path.startswith("/number/Num Scans/set"):
            MOCK["fp_scans"] = int(float(value))
        elif path.startswith("/button/Enroll/press"):   # like the YAML + fingerprint_grow: one scan every 1.2 s
            fid, n = MOCK.get("fp_id", 0), MOCK.get("fp_scans", 3)
            MOCK["fp_gen"] = gen = MOCK.get("fp_gen", 0) + 1
            def ev(t, gen=gen):
                if MOCK["fp_gen"] == gen:
                    self.publish("text_sensor/Finger Event", t)
            ev("enroll_started:%d:%d" % (fid, n))
            for k in range(n):
                threading.Timer(1.2 * (k + 1), ev, ["enroll_scan:%d:%d" % (fid, k + 1)]).start()
            if MODE == "fpfail":
                threading.Timer(1.2 * n + 0.5, ev, ["enroll_failed:%d" % fid]).start()
            else:
                def done(gen=gen):
                    if MOCK["fp_gen"] == gen:
                        MOCK["fp_count"] = MOCK.get("fp_count", 3) + 1
                        self.publish("sensor/Fingerprint Count", MOCK["fp_count"])
                        self.publish("text_sensor/Finger Event", "enrolled:%d" % fid)
                threading.Timer(1.2 * n + 0.5, done).start()
        elif path.startswith("/button/Cancel enroll/press"):
            MOCK["fp_gen"] = MOCK.get("fp_gen", 0) + 1
            self.publish("text_sensor/Finger Event", "enroll_cancelled")
        elif path.startswith("/button/Remove finger/press"):
            MOCK["fp_count"] = max(0, MOCK.get("fp_count", 3) - 1)
            self.publish("sensor/Fingerprint Count", MOCK["fp_count"])
            self.publish("text_sensor/Finger Event", "deleted:%d" % MOCK.get("fp_id", 0))
        elif path.startswith("/button/Remove all/press"):
            MOCK["fp_count"] = 0
            self.publish("sensor/Fingerprint Count", 0)
            self.publish("text_sensor/Finger Event", "deleted_all")
        elif path.startswith("/text/New User Name/set"):
            MOCK["name"] = value
        elif path.startswith("/button/Rename User/press") and MODE != "relockfail":
            MOCK["users"][MOCK["slot"]] = (MOCK["name"], MOCK["users"].get(MOCK["slot"], ("", "P"))[1])
            self.publish_users()
        elif path.startswith("/button/Set User Rights/press") and MODE != "relockfail":
            letter = {"Admin": "A", "Permanent": "P", "Timed": "T", "Blocked": "B"}[MOCK["selects"].get("New User Rights", "Permanent")]
            MOCK["users"][MOCK["slot"]] = (MOCK["users"].get(MOCK["slot"], ("", "P"))[0], letter)
            self.publish_users()
        # Like the component: a read publishes "<slot>: <program>", a save publishes the read-back.
        if path.startswith("/number/Admin User Slot/set"):
            MOCK["slot"] = int(float(value))
        elif path.startswith("/text/User Program Text/set"):
            MOCK["text"] = value
        elif path.startswith("/button/Read User Program/press") or path.startswith("/button/Save User Program/press"):
            is_save = path.startswith("/button/Save")
            if is_save:
                MOCK["programs"][MOCK["slot"]] = MOCK["text"]
            if (MODE == "noread" and not is_save) or (MODE == "slowsave" and is_save):
                self.send_response(200); self.end_headers()
                return   # test mode: this press is not answered
            text = f'{MOCK["slot"]}: {MOCK["programs"].get(MOCK["slot"], "none")}'
            with LOCK:
                if ACTIVE[0] > 0:   # like ESPHome: no buffering for a client that is not connected
                    PENDING.append({"id": "text_sensor/User Program", "value": text, "state": text})
        if (path.startswith("/text/") or path.startswith("/number/Night Lock")) and "/set" in path:
            parts = path.split("?")[0].split("/")
            self.publish(parts[1] + "/" + parts[2], value)   # like the template entities (optimistic)
        if path.startswith("/switch/Log Auto Read/turn_"):   # optimistic template switch
            on = path.split("?")[0].endswith("turn_on")
            with LOCK:
                if ACTIVE[0] > 0:
                    PENDING.append({"id": "switch/Log Auto Read", "value": on, "state": "ON" if on else "OFF"})
        self.send_response(200); self.end_headers()


STREAM_SECONDS = int(sys.argv[4]) if len(sys.argv) > 4 else 30   # optional: shorter stream to test reconnects
# optional test mode, see the usage line; the entity sets noshelly/nomac/minimal combine with one mode: "unpaired+minimal"
_FLAGS = (sys.argv[5] if len(sys.argv) > 5 else "").split("+")
SETS = {f for f in _FLAGS if f in ("noshelly", "nomac", "minimal", "finger", "fw", "demo")}
MODE = next((f for f in _FLAGS if f and f not in SETS), "")
if MODE in ("unpaired", "pairnoscan"):   # no user key / id yet: the UI opens its setup wizard
    STATES = [(i, "" if i == "text/User Key" else "nan" if i == "number/User ID" else v, "" if i == "text/User Key" else "NA" if i == "number/User ID" else st)
              for (i, v, st) in STATES]
if "noshelly" in SETS:   # YAML without the shelly_dw component
    STATES = [x for x in STATES if x[0] not in ("text/Shelly MAC", "binary_sensor/Status", "sensor/Shelly Battery")]
if "nomac" in SETS:   # shelly_dw configured, no sensor MAC set
    STATES = [(i, "" if i == "text/Shelly MAC" else v, st) for (i, v, st) in STATES]
if "minimal" in SETS:   # a plain lock YAML: no administration, door sensor, night lock or log
    KEEP = ("text_sensor/Lock State", "text_sensor/Low Battery", "text_sensor/Lock BLE State", "sensor/Uptime Sensor",
            "text/Mac Address", "number/User ID", "text/User Key", "text/Pairing Card Key", "button/Pair",
            "button/Connect", "button/Disconnect", "button/Request Status", "sensor/Lock Status Uptime")
    STATES = [x for x in STATES if x[0] in KEEP]
if "finger" in SETS:   # fingerprint_grow device (fingerprint.yaml): 3 fingers, 2 of them named
    STATES = STATES + [
        ("text_sensor/Finger Event", "ready", "ready"), ("text/Finger Names", "1:Alex;2:Kim", None),
        ("sensor/Fingerprint Count", 3, "3"), ("sensor/Fingerprint Capacity", 200, "200"),
        ("sensor/Fingerprint Security Level", 3, "3"), ("sensor/Fingerprint Last Finger ID", 2, "2"),
        ("sensor/Fingerprint Last Confidence", 140, "140"), ("number/Finger ID", "0", "0"), ("number/Num Scans", "3", "3"),
        ("select/State", "ALWAYS_OFF", "ALWAYS_OFF"), ("select/Color", "BLUE", "BLUE"),
    ] + [("button/" + b, None, None) for b in ("Enroll", "Cancel enroll", "Remove finger", "Remove all", "Set Color")]
if "fw" in SETS:   # ota platforms web_server (upload) and http_request ("Firmware URL" + "Firmware Update")
    STATES = STATES + [("text/Firmware URL", "", None), ("button/Firmware Update", None, None)]
LOCK = threading.Lock()
PENDING = []
ACTIVE = [0]   # connected /events streams
MOCK = {"gen": 0, "down_until": 0, "busy_until": 0, "slot": 0, "text": "", "programs": {2: "Tu,Fr 0800-1200"}, "dropped": set(), "skipped": False,
        "selects": {}, "relock": {}, "name": "",
        "users": {0: ("Alex iPhone", "A"), 1: ("Robin", "P"), 2: ("Cleaning", "T"), 3: ("ESP Door", "A"), 6: ("Guest Card", "B")}}



def restart(down=3.0):
    """The device restarts: open streams close, /events is refused while it boots, the uptime starts at 0."""
    with LOCK:
        MOCK["gen"] += 1
        MOCK["busy_until"] = 0
        MOCK["down_until"] = time.time() + down
        BOOT[0] = time.time() + down
        PENDING[:] = []


ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
