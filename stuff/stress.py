import os, sys, termios, time, select
fd = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY)
a = termios.tcgetattr(fd); a[0]=a[1]=a[3]=0; a[2]=termios.CS8|termios.CREAD|termios.CLOCAL; a[4]=a[5]=termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a); termios.tcflush(fd, termios.TCIOFLUSH)
def q(cmd, end=b"\n", t=1.0):
    os.write(fd, cmd.encode()+end); data=b""; stop=time.time()+t
    while time.time()<stop and not data.endswith(b"\n"):
        if select.select([fd],[],[],0.05)[0]: data+=os.read(fd,4096)
    return data
# 1) CRLF terminator and messages with several units
print("CRLF       :", q("*IDN?", b"\r\n"), q(":SYST:ERR?", b"\r\n"))
print("multi-unit :", q(":RS485:BAUD 19200;PAR ODD;:RS485:CONF?"), q("*RST;:RS485:CONF?;:SPI:CONF?", t=1.5))
# 2) >1 KB of traffic so messages straddle the input ring wrap point; count bad replies
bad = 0
for i in range(150):
    r = q(":SYSTem:ERRor:COUNt?")
    if r != b"0\n": bad += 1; print("  bad reply", i, r)
print("wrap test  : 150 queries (~3.1 KB),", bad, "bad replies;", q("SYST:ERR?"))
# 3) error queue overflow: 20 errors -> 15 kept + "Queue overflow"
for i in range(20): os.write(fd, b":NOPE\n"); time.sleep(0.02)
time.sleep(0.2)
print("queue count:", q("SYST:ERR:COUN?"))
errs=[q("SYST:ERR?") for _ in range(17)]
print("first/15th/16th/17th:", errs[0], errs[14], errs[15], errs[16])
