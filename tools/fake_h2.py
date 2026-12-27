#!/usr/bin/env python3
"""Stand-in for a NovaStar H2, for bench tests: checks the request signature,
stores the brightness and reports it back. Project ID: benchpid.

    python3 tools/fake_h2.py [address]      # default 0.0.0.0, port 8000

From the same address, GET /?set=33 changes the level behind the station's back.
On Windows allow inbound TCP 8000, and give the hotspot address (192.168.137.1)
if something else already listens on that port."""
import base64, hashlib, http.server, json, sys, time, urllib.parse

PID = "benchpid"
HOST = sys.argv[1] if len(sys.argv) > 1 else "0.0.0.0"
level = [70]


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


class H(http.server.BaseHTTPRequestHandler):
    def reply(self, data):
        out = json.dumps(data).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(out)))
        self.end_headers()
        self.wfile.write(out)

    def do_POST(self):
        try:
            m = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            stamp, body = m["timeStamp"], m["body"]
            good = base64.b64encode(hashlib.md5((stamp + PID).encode()).hexdigest().encode()).decode()
            if m["pId"] != PID or m["sign"] != good:
                log("BAD SIGNATURE from", self.client_address[0])
                return self.reply({"status": "1", "msg": "bad signature", "body": {}})
            skew = abs(time.time() - int(stamp) / 1000)
            if self.path == "/open/api/screen/writeBrightness":
                level[0] = body["brightness"]
                log(self.client_address[0], "write", level[0], "clock skew %.0fs" % skew)
                return self.reply({"status": "0", "msg": "ok", "body": {}})
            if self.path == "/open/api/screen/readDetail":
                log(self.client_address[0], "read ->", level[0])
                # padding: a real screen description runs to many kilobytes
                layers = [{"layerId": i, "name": "layer %d" % i, "brightness": 3} for i in range(200)]
                return self.reply({"status": "0", "msg": "ok", "body": {
                    "layers": layers, "brightness": level[0], "screenBrightness": level[0]}})
            log("unknown path", self.path)
            self.reply({"status": "1", "msg": "unknown path", "body": {}})
        except Exception as e:
            log("bad request:", e)
            self.reply({"status": "1", "msg": "bad request", "body": {}})

    def do_GET(self):  # this PC only: change the level behind the station's back
        q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
        if self.client_address[0] in ("127.0.0.1", HOST) and "set" in q:
            level[0] = int(q["set"][0])
            log("changed by hand to", level[0])
        self.reply({"brightness": level[0]})

    def log_message(self, *a):
        pass


log("fake H2 listening on 8000")
http.server.ThreadingHTTPServer((HOST, 8000), H).serve_forever()
