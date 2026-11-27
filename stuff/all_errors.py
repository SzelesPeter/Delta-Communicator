#!/usr/bin/env python3
"""Trigger every reachable error of the Delta SCPI firmware and read the error queue after each group.
Usage: all_errors.py /dev/ttyUSB0"""
import os, sys, termios, time, select

fd = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY)
a = termios.tcgetattr(fd)
a[0] = a[1] = a[3] = 0
a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
a[4] = a[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a)
termios.tcflush(fd, termios.TCIOFLUSH)


def send(data, pause=0.08):
    os.write(fd, data if isinstance(data, bytes) else data.encode() + b"\n")
    time.sleep(pause)


def drain(timeout=0.2):
    data, end = b"", time.time() + timeout
    while time.time() < end:
        if select.select([fd], [], [], 0.02)[0]:
            data += os.read(fd, 65536)
            end = time.time() + timeout
    return data


def query(cmd, timeout=1.0):
    os.write(fd, cmd.encode() + b"\n")
    data, end = b"", time.time() + timeout
    while time.time() < end and not data.endswith(b"\n"):
        if select.select([fd], [], [], 0.02)[0]:
            data += os.read(fd, 4096)
    return data.decode(errors="replace").strip()


def read_errors():
    errors = []
    for _ in range(40):
        e = query("SYST:ERR?")
        if e.startswith("0,") or e == "":
            break
        errors.append(e)
    return errors


total = []


def test(title, commands, pause=0.08):
    drain()
    for c in commands:
        send(c, pause)
    drain(0.3)                 # throw away replies of commands that succeeded
    errs = read_errors()
    total.extend(errs)
    shown = (commands[0] if isinstance(commands[0], str) else repr(commands[0][:30]))
    print(f"\n## {title}\n   sent: {shown[:70]}{' ...' if len(commands) > 1 else ''}")
    for e in errs:
        print(f"   -> {e}")
    if not errs:
        print("   -> (no error)")


query("*CLS")
send("*RST", 0.5)
read_errors()

# ---------------- parser errors (PET_SCPI.c) ----------------
test("-102 Syntax error", ["123"])
test("-103 Invalid separator", ["*IDN?)"])
test("-104 Data type error", [":SYST:LD @,1"])
test("-108 Parameter not allowed", ["*IDN? 5"])
test("-109 Missing parameter (2nd)", [":SYST:LD 1"])
test("-109 Missing parameter (1st)", [":IO:READ?"])
test("-113 Undefined header", [":FOO:BAR"])
test("-113 Incomplete command header", [":SYST"])
test("-150 String data error (no quotes)", [":USART1:WRIT hello"])
test("-100 Too many commands in one message", [";".join([":SYST:ERR:COUN?"] * 9)])
test("-363 Input buffer overrun", [b"A" * 1100, b"\n"], pause=0.3)

# ---------------- -350 queue overflow ----------------
test("-350 Queue overflow (20 errors into a 16-entry queue)", [":NOPE"] * 20, pause=0.03)

# ---------------- command handler errors (PET_SCPI_Commands.c) ----------------
test("-221 Settings conflict", [
    ":CAN:WRIT 0x123,\"01\"",          # CAN off
    ":IO:WRIT 5,1",                    # IO_5 is an input
    ":IO:READ? 1",                     # IO_1 is analog
    ":IO:MODE 1,INP", ":IO:ANAL? 1",   # IO_1 no longer analog
    ":IO:MODE 1,ANAL",
])
test("-222 Data out of range", [
    ":IO:MODE 9,INP", ":SPI:MODE 7", ":I2C:FREQ 5", ":USART1:BAUD 10", ":CAN:BITR 12345",
    ":I2C:WRIT 0x80,\"00\"", ":I2C:READ? 0x50,0", ":I2C:REG:WRIT 0x50,0x100,\"00\"",
    ":CAN:MODE LOOP", ":CAN:ENAB ON", ":CAN:WRIT 0x20000000,\"01\"", ":CAN:ENAB OFF",
    ":SPI:FREQ 1000",
])
test("-224 Illegal parameter value", [
    ":IO:MODE 7,ANAL", ":IO:MODE 1,XYZ", ":IO:PULL 5,SIDE", ":IO:MODE 6,OUTP", ":IO:WRIT 6,MAYBE", ":IO:ANAL? 5",
    ":SPI:ORD XYZ", ":USART1:PAR MARK", ":USART1:STOP 3", ":CAN:MODE FAST", ":CAN:ENAB MAYBE",
    ":I2C:FREQ abc",
])
test("-224 Illegal parameter value (cont.)", [":USART1:BAUD abc", ":CAN:BITR abc", ":SPI:FREQ abc"])
test("-150 String data error (handlers)", [
    ":USART1:WRIT \"bad\\q\"", ":I2C:WRIT 0x50,\"XYZ\"", ":SPI:TRAN? \"ABC\"",
    ":CAN:MODE LOOP", ":CAN:ENAB ON", ":CAN:WRIT 0x123,\"010203040506070809\"", ":CAN:ENAB OFF",
])

# ---------------- device-specific errors ----------------
test("101 I2C (no pull-ups on PB6/PB7)", [":I2C:SCAN?", ":I2C:READ? 0x50,2", ":I2C:REG:READ? 0x50,0,1"], pause=0.4)
test("502 CAN frame not acknowledged (normal mode, no bus)",
     [":CAN:MODE NORM", ":CAN:ENAB ON", ":CAN:WRIT 0x123,\"01\"", ":CAN:ENAB OFF"], pause=0.15)
test("503 CAN receive overflow (35 loopback frames, 31 fit)",
     [":CAN:MODE LOOP", ":CAN:ENAB ON"] + [f":CAN:WRIT {i},\"{i:02X}\"" for i in range(35)] + [":CAN:ENAB OFF"],
     pause=0.03)

# -363 on the SCPI port itself: USART1 at 300 baud keeps the firmware busy ~7 s
# while 1200 bytes arrive on USART3 (its receive buffer holds 1023)
drain()
send(":USART1:BAUD 300")
send(":USART1:WRIT \"" + "x" * 200 + "\"", 0.3)
send(b" " * 1200, 8.5)
send(b"\n", 0.3)
errs = read_errors()
total.extend(errs)
print("\n## -363 SCPI port receive overflow (busy handler + 1200 bytes)")
for e in errs:
    print(f"   -> {e}")

send("*RST", 0.5)
print("\n## after *RST:", query("SYST:ERR:COUN?"), "errors queued,", query(":USART1:CONF?"))
print("\nDistinct errors seen:")
for e in sorted(set(total), key=lambda s: (int(s.split(",")[0]), s)):
    print("  ", e)
os.close(fd)
