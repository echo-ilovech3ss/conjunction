#!/usr/bin/env python3
"""Drive a QEMU VM over QMP for release checks: screenshots, keys and power."""
import argparse
import json
import socket
import subprocess
import sys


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


def main():
    p = argparse.ArgumentParser()
    p.add_argument("socket")
    sub = p.add_subparsers(dest="cmd", required=True)
    shot = sub.add_parser("shot")
    shot.add_argument("png")
    key = sub.add_parser("key", help="one chord per argument, e.g. ret alt-f4")
    key.add_argument("chords", nargs="+")
    sub.add_parser("quit")
    a = p.parse_args()
    if a.cmd == "shot":
        qmp(a.socket, {"execute": "screendump", "arguments": {"filename": a.png, "format": "png"}})
    elif a.cmd == "key":
        qmp(a.socket, *(
            {"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in c.split("-")]}}
            for c in a.chords
        ))
    else:
        qmp(a.socket, {"execute": "quit"})


if __name__ == "__main__":
    sys.exit(main())
