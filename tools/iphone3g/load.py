#!/usr/bin/env python3
"""Send a kernel (and optional RAM disk) to OpenIBoot and jump.

Requires the phone to be sitting in the OpenIBoot console (USB 0525:1280)
and oibc on PATH. Example:

    tools/iphone3g/load.py build/arm-iphone3g/kernel-iphone3g.bin \
        --blob build/arm-iphone3g/ramdisk.img
"""

import argparse
import os
import pty
import re
import select
import signal
import sys
import time

CAPTURE_LIMIT = 64 * 1024


def drain(fd, seconds, until=None, output=None):
    end = time.time() + seconds
    matched = False
    while time.time() < end:
        ready, _, _ = select.select([fd], [], [], 0.1)
        if not ready:
            continue
        try:
            data = os.read(fd, 4096)
        except OSError:
            break
        if not data:
            break
        text = data.decode("utf-8", "replace")
        sys.stdout.write(text)
        sys.stdout.flush()
        if output is not None:
            output.append(data)
            if len(output) > CAPTURE_LIMIT:
                del output[:len(output) - CAPTURE_LIMIT]
        if until and re.search(until, b"".join(output).decode("utf-8", "replace")):
            matched = True
            break
    return matched


def send_file(fd, path, address, timeout):
    path = os.path.abspath(path)
    print(f"[*] sending {path} -> {address} ({os.path.getsize(path)} bytes)")
    os.write(fd, f"!{path}@{address}\n".encode())
    if not drain(fd, timeout, r"Received file", []):
        raise SystemExit(f"[!] timeout waiting for {os.path.basename(path)}")
    time.sleep(0.3)


def check_console(fd, attempts=6, timeout=3.0):
    for attempt in range(attempts):
        print(f"[*] checking OpenIBoot console ({attempt + 1}/{attempts})")
        os.write(fd, b"version\n")
        if drain(fd, timeout, r"ACM: Done: version", []):
            return True
        time.sleep(1.0)
    return False


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("kernel")
    parser.add_argument("--kernel-addr", default="0x09000000")
    parser.add_argument("--blob")
    parser.add_argument("--blob-addr", default="0x09200000")
    parser.add_argument("--capture", type=float, default=3.0)
    parser.add_argument("--oibc", default="oibc")
    args = parser.parse_args()

    pid, fd = pty.fork()
    if pid == 0:
        os.chdir("/tmp/")
        os.execvp(args.oibc, [args.oibc])

    try:
        if not drain(fd, 5.0, r"OiB client connected", []):
            print("\n[!] oibc did not connect - is the phone in the OpenIBoot console?")
            return 2

        if not check_console(fd):
            print("\n[!] OpenIBoot console is not answering; not sending files.")
            return 3

        send_file(fd, args.kernel, args.kernel_addr, 15.0)
        if args.blob:
            send_file(fd, args.blob, args.blob_addr, 30.0)

        print(f"[*] jumping to {args.kernel_addr}")
        os.write(fd, f"go {args.kernel_addr}\n".encode())
        drain(fd, args.capture)

        print("\n[*] done", flush=True)
    finally:
        for sig in (signal.SIGTERM, signal.SIGKILL):
            try:
                os.kill(pid, sig)
            except OSError:
                pass
            try:
                os.killpg(pid, sig)
            except OSError:
                pass
            for _ in range(20):
                wpid, _ = os.waitpid(pid, os.WNOHANG)
                if wpid:
                    break
                time.sleep(0.1)
            else:
                continue
            break


if __name__ == "__main__":
    sys.exit(main() or 0)
