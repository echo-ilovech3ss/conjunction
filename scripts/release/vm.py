#!/usr/bin/env python3
"""Drive a QEMU VM over QMP for release checks: screenshots, keys and power."""
import argparse
import json
import socket
import subprocess
import sys
import time


def qmp(path, *commands):
    with socket.socket(socket.AF_UNIX) as s:
        s.connect(path)
        f = s.makefile("rw")
        f.readline()
        for command in ({"execute": "qmp_capabilities"}, *commands):
            f.write(json.dumps(command) + "\n")
            f.flush()
            while True:
                reply = json.loads(f.readline())
                if "error" in reply:
                    raise SystemExit(f"QMP error: {reply['error']}")
                if "return" in reply:
                    break


SHIFTED = {"_": "minus"}
PLAIN = {" ": "spc", "-": "minus", ".": "dot", "/": "slash"}


def type_chord(c):
    if c in SHIFTED or c.isupper():
        return ["shift", SHIFTED.get(c, c.lower())]
    return [PLAIN.get(c, c)]


def send_keys(keys):
    return {"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in keys]}}


def move(path, x, y, width, height):
    def pos(axis, value, size):
        return {"type": "abs", "data": {"axis": axis, "value": value * 32767 // size}}

    qmp(path, {"execute": "input-send-event", "arguments": {"events": [pos("x", x, width), pos("y", y, height)]}})


def click(path, x, y, width, height):
    """Click a pixel position on the USB tablet, which uses a 0..32767 range."""
    def button(down):
        return {"execute": "input-send-event",
                "arguments": {"events": [{"type": "btn", "data": {"button": "left", "down": down}}]}}

    move(path, x, y, width, height)
    time.sleep(0.3)
    qmp(path, button(True))
    time.sleep(0.1)
    qmp(path, button(False))


def type_text(path, text):
    for c in text:
        qmp(path, send_keys(type_chord(c)))
        time.sleep(0.12)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("socket")
    sub = p.add_subparsers(dest="cmd", required=True)
    shot = sub.add_parser("shot")
    shot.add_argument("png")
    key = sub.add_parser("key", help="one chord per argument, e.g. ret alt-f4")
    key.add_argument("chords", nargs="+")
    typ = sub.add_parser("type")
    typ.add_argument("text")
    sub.add_parser("quit")
    a = p.parse_args()
    if a.cmd == "shot":
        qmp(a.socket, {"execute": "screendump", "arguments": {"filename": a.png, "format": "png"}})
    elif a.cmd == "key":
        qmp(a.socket, *(send_keys(c.split("-")) for c in a.chords))
    elif a.cmd == "type":
        type_text(a.socket, a.text)
    else:
        qmp(a.socket, {"execute": "quit"})


if __name__ == "__main__":
    sys.exit(main())
