#!/usr/bin/env python3
"""Set or read the screen brightness of a NovaStar H series device from a laptop.

    python3 h2_brightness.py --host 192.168.1.50 --pid YOUR_PID --brightness 40
    python3 h2_brightness.py --host 192.168.1.50 --pid YOUR_PID --read
    python3 h2_brightness.py --selftest
"""
import argparse, base64, hashlib, json, time, urllib.request


def sign(timestamp, pid):
    return base64.b64encode(hashlib.md5((timestamp + pid).encode()).hexdigest().encode()).decode()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host")
    p.add_argument("--port", type=int, default=8000)
    p.add_argument("--pid")
    p.add_argument("--brightness", type=int, choices=range(101), metavar="0-100")
    p.add_argument("--screen-id", type=int, default=0)
    p.add_argument("--device-id", type=int, default=0)
    p.add_argument("--read", action="store_true", help="only read what the H2 reports")
    p.add_argument("--selftest", action="store_true")
    a = p.parse_args()
    if a.selftest:  # NovaStar's published example
        assert sign("1689586062335", "YmRj") == "YjlhMWRmZTVlNzJhYTg4MTgzMDFhNTdlOWE0NjMyNDc="
        print("ok")
        return
    if not (a.host and a.pid) or (a.brightness is None and not a.read):
        p.error("--host, --pid and --brightness or --read are required")

    def post(endpoint, **extra):
        timestamp = str(int(time.time() * 1000))
        body = {"screenId": a.screen_id, "deviceId": a.device_id, **extra}
        data = json.dumps({"body": body, "sign": sign(timestamp, a.pid), "pId": a.pid, "timeStamp": timestamp}).encode()
        request = urllib.request.Request(f"http://{a.host}:{a.port}/open/api/screen/{endpoint}", data,
                                         {"Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=5) as response:
            return json.loads(response.read())

    if a.brightness is not None:
        print("write:", post("writeBrightness", brightness=a.brightness))
    answer = post("readDetail")
    detail = answer.get("body") or {}
    print("read: status", answer.get("status"), answer.get("msg"), "| brightness", detail.get("brightness"),
          "| screenBrightness", detail.get("screenBrightness"))


if __name__ == "__main__":
    main()
