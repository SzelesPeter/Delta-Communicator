#!/usr/bin/env python3
"""Minimal SCPI client over a serial port (no pyserial needed).
Usage: scpi.py /dev/ttyUSB0 'CMD1' 'CMD2?' ...
Every argument is sent as one line ending in \n; queries (containing '?') wait for one reply line."""
import os, sys, termios, time, select

port = sys.argv[1]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
attrs = termios.tcgetattr(fd)
attrs[0] = 0                                   # iflag
attrs[1] = 0                                   # oflag
attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
attrs[3] = 0                                   # lflag (raw)
attrs[4] = attrs[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, attrs)
termios.tcflush(fd, termios.TCIOFLUSH)


def read_line(timeout=float(os.environ.get("SCPI_TIMEOUT", "1.5"))):
    data = b""
    end = time.time() + timeout
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            data += os.read(fd, 4096)
            if data.endswith(b"\n"):
                break
    return data


for command in sys.argv[2:]:
    os.write(fd, command.encode() + b"\n")
    if "?" in command.split(" ")[0]:
        reply = read_line()
        print(f"{command!r:45} -> {reply!r}")
    else:
        time.sleep(0.15)
        extra = read_line(0.05)
        print(f"{command!r:45}    (no reply expected){'  UNEXPECTED: ' + repr(extra) if extra else ''}")
os.close(fd)
