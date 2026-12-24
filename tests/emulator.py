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


def run(args, timeout):
    with slot():
        return subprocess.run(["nice", "-n", "15", *args], capture_output=True, text=True, timeout=timeout)
