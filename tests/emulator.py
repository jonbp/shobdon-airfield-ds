"""Runs the headless emulator politely: at low priority, and never more than four at once on the whole machine, however many test
scripts are running.  (Two dozen at once once starved the Mac's display server until it restarted and logged the user out.)"""
import contextlib
import fcntl
import os
import subprocess
import tempfile
import time

LIMIT = 4


@contextlib.contextmanager
def slot():
    files = [open(f"{tempfile.gettempdir()}/dsrun-slot-{i}.lock", "w") for i in range(LIMIT)]
    try:
        while True:
            for f in files:
                try:
                    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    yield
                    return
                except BlockingIOError:
                    pass
            time.sleep(0.1)
    finally:
        for f in files:
            f.close()                                       # also gives the lock back


def summer(script):
    """The countryside goes by the date: a script that does not set the clock gets a day in June."""
    return script if "clock " in script else "clock 2026 6 15 12 0\n" + script


def run(args, timeout):
    with slot():
        return subprocess.run(["nice", "-n", "15", *args], capture_output=True, text=True, timeout=timeout)

# A stand-in for the launcher that a game goes back to.  It lies where a real one leaves its code (0x02FF4000, the end of the memory), and does what libnds
# expects: on the ARM9 it has the ARM7 restarted, and shakes hands with it.  Then each of the two says that it has got there: 7 and 9.
#   arm9:  IME = 0, caches and protection off; [0x02FFFE34] = arm7; 0x0C04000C to the other processor; wait until it answers 1, say 1, wait for 0, say 0;
#          [0x023F5004] = 9; stay here            arm7:  [0x023F5000] = 7; stay here
_CODE = """
746F6F62 62757473 02FF4014 02FF4084 00000000 E3A0C301 E58CC208 E59F1070 EE011F10 E3A00000 EE070F15 EE070F16
EE070F9A E28F1048 E59F0058 E5801000 E59F0054 E58C0188 E28C3D06 E1D300B0 E200000F E3500001 1AFFFFFB E3A00C01
E1C300B0 E1D300B0 E210000F 1AFFFFFC E1C300B0 E59F0024 E3A01009 E5801004 EAFFFFFE E59F0014 E3A01007 E5801000
EAFFFFFE 00002078 02FFFE34 0C04000C 023F5000"""
LAUNCHER = "poke 0x023F5000 4 0\npoke 0x023F5004 4 0\n" + "".join(f"poke 0x{0x023F4000 + i * 4:08X} 4 {int(w, 16) - (int(w, 16) >> 31 << 32)}\n" for i, w in enumerate(_CODE.split()))
QUIT = "hold L+R+START+SELECT\nuntil 0x023F5000 4 == 7 400\nrel\nuntil 0x023F5004 4 == 9 2\n"       # (the power button of a DSi does the same)
