"""Minvex read-only temperature endpoint for a trusted test network.

Choose a sensor whose Linux driver exposes an integer in millidegrees Celsius.
Example: python3 PiTemperature.py --device stop-1 --sensor /sys/class/hwmon/hwmon0/temp1_input
"""

import argparse
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from pathlib import Path
import re
import time
import uuid


def read_temperature(sensor):
    with sensor.open("rb") as stream:
        data = stream.read(64)
    if len(data) == 64 or not re.fullmatch(rb"[+-]?[0-9]+\s*", data):
        raise ValueError("expected integer millidegrees Celsius")
    temp = int(data) / 1000
    if not -273.15 <= temp <= 1000:
        raise ValueError("sample outside the demo range")
    return temp


class TemperatureServer(HTTPServer):
    # Serialize reads and sequence assignment for a single PC polling at 1 Hz.
    def __init__(self, args):
        super().__init__((args.bind, args.port), TemperatureHandler)
        self.args = args
        self.session = uuid.uuid4().hex  # Sensor process restart also resets the sequence.
        self.start = time.monotonic()
        self.sequence = 0
        self.previous = None
        self.requests = 0

    def sample(self):
        self.requests += 1
        repeat = self.args.repeat_every
        if repeat and self.previous and self.requests % repeat == 0:
            return self.previous
        self.previous = None
        temperature = read_temperature(self.args.sensor)
        self.sequence += 1
        self.previous = json.dumps({
            "time": time.monotonic() - self.start, "tempC": temperature
        }, separators=(",", ":")).encode("ascii")
        return self.previous


class TemperatureHandler(BaseHTTPRequestHandler):
    timeout = 2

    def do_GET(self):
        if self.path != "/temperature":
            self.send_error(404)
            return
        try:
            payload = self.server.sample()
        except (OSError, ValueError):
            self.send_error(503, "Temperature unavailable")
            return
        print(self.server.sequence, payload.decode("ascii"), flush=True)
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Minvex-Device", self.server.args.device)
        self.send_header("X-Minvex-Session", self.server.session)
        self.send_header("X-Minvex-Sequence", str(self.server.sequence))
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, *_):
        pass  # Do not log arbitrary request paths.


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", required=True)
    parser.add_argument("--sensor", type=Path, required=True)
    parser.add_argument("--bind", default="127.0.0.1", help="trusted LAN IPv4 address")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--repeat-every", type=int, default=0, metavar="N",
                        help="test only, resend the previous sample every N requests")
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_.-]{1,64}", args.device):
        parser.error("expected a short ASCII device ID")
    if not 0 <= args.port <= 65535 or args.repeat_every < 0 or args.repeat_every == 1:
        parser.error("expected port 0..65535 and repeat interval 0 or >= 2")
    with TemperatureServer(args) as server:
        host, port = server.server_address
        print(f"http://{host}:{port}/temperature", args.device, server.session, flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
