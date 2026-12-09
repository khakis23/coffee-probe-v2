#!/usr/bin/env python3
"""Capture the board's serial log for a fixed time, without an interactive terminal.

`idf.py monitor` needs a real TTY, which agents don't have. This reads the port for N seconds,
prints each line with a timestamp (seconds since start), and optionally saves it to a file.
Opening leaves the reset lines deasserted. A lost connection is retried for up to five seconds.
Exit status is 0 on success, 1 if --until never matches, or 2 for an unrecovered disconnect.

    scripts/serial_capture.py --seconds 15 --reset        # auto-detect port, reboot board first
    scripts/serial_capture.py --port /dev/cu.usbmodem1101 --seconds 60 --out log.txt
    scripts/serial_capture.py --until "Project build complete|Guru Meditation" --seconds 30

Panic backtraces are NOT decoded here. Decode with the build folder's ELF (see the device skill):
    riscv32-esp-elf-addr2line -pfiaC -e <build>/coffee_probe.elf 0x4200abcd 0x4200ef01

Needs pyserial, which every ESP-IDF Python env has: run it with the IDF Python, e.g.
    ~/.espressif/python_env/idf5.3_py3.14_env/bin/python scripts/serial_capture.py ...
"""
import argparse
import errno
import glob
import os
import re
import sys
import time
from contextlib import suppress

try:
    import serial  # pyserial
except ImportError:
    sys.exit("pyserial missing: run with the ESP-IDF Python (see the docstring).")


SERIAL_ERRORS = (serial.SerialException, OSError)


def discover_ports():
    ports = []
    for pattern in ("/dev/cu.usbmodem*", "/dev/cu.usbserial-*", "/dev/cu.SLAB_USBtoUART*",
                    "/dev/cu.wchusbserial*"):
        ports += glob.glob(pattern)
    return ports


def find_port():
    ports = discover_ports()
    if not ports:
        sys.exit("NO BOARD: no USB serial port found. Ask Tyler to plug the board in.")
    if len(ports) > 1:
        sys.exit(f"Several serial ports, pass --port: {' '.join(ports)}")
    return ports[0]


def open_port(port, baud):
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 0.2
    # macOS raises DTR and RTS when the port opens, and pyserial then applies DTR before RTS.
    # Clearing DTR first would leave RTS on, DTR off for a moment: the ESP32-C3's USB port reads
    # that as "reset" and reboots the board (seen 2026-12-08, losing the running log). Keep DTR
    # on while RTS drops (DTR alone only matters at reset), then drop DTR. On a DevKit with a
    # USB-UART chip and the usual two-transistor reset circuit this is also safer than the old
    # order, though a driver that raises RTS before DTR on open could still reset it (Codex review).
    ser.dtr = True
    ser.rts = False
    ser.open()
    try:
        ser.dtr = False
    except OSError as exc:
        # Ports without modem lines: pyserial ignores these same errors during open().
        if exc.errno not in (errno.EINVAL, errno.ENOTTY):
            ser.close()
            raise
    return ser


def port_family(port):
    return "usbmodem" if "usbmodem" in port else "usbserial"


def retry_open(port, baud, *, reconnect=False):
    deadline = time.monotonic() + 5
    family = port_family(port)
    while True:
        candidate = port
        if reconnect and not os.path.exists(port):
            candidates = [path for path in discover_ports() if port_family(path) == family]
            if len(candidates) == 1:
                candidate = candidates[0]
        try:
            ser = open_port(candidate, baud)
            if candidate != port:
                print(f"(port changed to {candidate})", flush=True)
            return ser, candidate
        except SERIAL_ERRORS:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise
            time.sleep(min(0.3, remaining))


def reconnect_port(ser, port, baud):
    with suppress(*SERIAL_ERRORS):
        ser.close()
    try:
        return retry_open(port, baud, reconnect=True)
    except SERIAL_ERRORS as exc:
        print(f"Connection lost and could not reopen {port}: {exc}", file=sys.stderr)
        return None, port


def reset_board(ser):
    # Same line sequence esptool uses for a normal (non-download) reset: EN low, then high with
    # IO9/BOOT high. Works on native USB-Serial-JTAG (XIAO) and on DevKits with auto-reset circuits.
    ser.dtr = False
    ser.rts = True
    time.sleep(0.1)
    ser.rts = False


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--port")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--seconds", type=float, default=15)
    ap.add_argument("--reset", action="store_true", help="reboot the board before capturing")
    ap.add_argument("--until", help="stop early when a line matches this regex")
    ap.add_argument("--out", help="also write the log to this file")
    args = ap.parse_args()

    port = args.port or find_port()
    until = re.compile(args.until) if args.until else None
    try:
        ser, port = retry_open(port, args.baud)
    except SERIAL_ERRORS as exc:
        sys.exit(f"Cannot open {port}: {exc}")

    out = None
    matched = False
    buf = b""
    try:
        if args.reset:
            try:
                reset_board(ser)
                if port_family(port) == "usbmodem":
                    # Give native USB time to drop before checking for re-enumeration.
                    time.sleep(0.3)
                    if not os.path.exists(port):
                        ser, port = reconnect_port(ser, port, args.baud)
            except SERIAL_ERRORS:
                ser, port = reconnect_port(ser, port, args.baud)
            if ser is None:
                return 2

        out = open(args.out, "w", encoding="utf-8") if args.out else None
        start = time.monotonic()
        while time.monotonic() - start < args.seconds and not matched:
            try:
                chunk = ser.read(1024)
            except SERIAL_ERRORS:
                ser, port = reconnect_port(ser, port, args.baud)
                if ser is None:
                    return 2
                buf = b""
                continue
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode("utf-8", errors="replace").rstrip("\r")
                line = re.sub(r"\x1b\[[0-9;]*m", "", line)  # strip ESP_LOG colour codes
                stamped = f"[{time.monotonic() - start:7.2f}] {line}"
                print(stamped, flush=True)
                if out:
                    out.write(stamped + "\n")
                if until and until.search(line):
                    matched = True
                    break
    finally:
        if ser is not None:
            with suppress(*SERIAL_ERRORS):
                ser.close()
        if out:
            out.close()
    if until and not matched:
        print(f"(--until pattern not seen in {args.seconds:g} s)")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
