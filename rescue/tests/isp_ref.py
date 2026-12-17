# /// script
# requires-python = ">=3.8"
# dependencies = []
# ///
"""
Runs tools/isp.py's own `write FILE --erase` code against a simulated loader and prints, as JSON, every 64-byte HID report it
sends (without the leading report id).  The rescue page's custom path must send exactly these.

  uv run --script rescue/tests/isp_ref.py tools/isp.py build/fw.bin

isp.py is Linux-only at import (fcntl, hidraw); the device class is replaced by a fake that answers like the STC8H loader
(the same answers as the Node mock in test.js), and time.sleep is skipped.
"""
import importlib.util, io, json, sys, time, types

sys.modules.setdefault('fcntl', types.ModuleType('fcntl'))     # only hidraw_info() uses it, and the fake never calls that
spec = importlib.util.spec_from_file_location('isp', sys.argv[1])
isp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(isp)

reports = []


def reply(payload):
    n = len(payload)
    f = bytearray([0x46, 0xb9, 0x68, 0, n + 6]) + bytes(payload)
    s = sum(f[2:]) & 0xffff
    return bytes(f + bytes([s >> 8, s & 255, 0x16]))


def handshake_info():                     # payload after the command byte 0x00 (isp.py's `d`)
    d = bytearray(40)
    d[15] = 0xf4                          # EEPROM area from 0xF400
    d[16] = 0x73; d[17] = 0x55            # loader 7.3.12U
    d[19] = 0xf7; d[20] = 0x84            # STC8H8K64U
    d[21] = 0x0c
    return bytes([0x00]) + bytes(d)


class Fake:
    def __init__(self, path, verbose=True):
        self.pending = None

    def send_frame(self, frame):
        pad = (-len(frame)) % isp.REPORT
        padded = frame + b'\x00' * pad
        for i in range(0, len(padded), isp.REPORT):
            reports.append(padded[i:i + isp.REPORT].hex())
        c = frame[5]
        if c == 0x00:
            self.pending = reply(handshake_info())
        elif c in (0x01, 0x05):
            self.pending = reply([c])
        elif c == 0x03:
            self.pending = reply([3, 1, 2, 3, 4, 5, 6, 7])
        elif c & 0x0f == 0x02:
            self.pending = reply([2, 0x54])
        else:
            self.pending = None               # 0xFF: the unit resets

    def recv_frame(self, timeout=2.0):
        r, self.pending = self.pending, None
        return r

    def cmd(self, cmd, data=b'', timeout=2.0):
        self.send_frame(isp.build(cmd, data))
        return self.recv_frame(timeout)


isp.Isp = Fake
time.sleep = lambda s: None
out, sys.stdout = sys.stdout, io.StringIO()   # isp.py's progress messages
try:
    rc = isp.write('fake', open(sys.argv[2], 'rb').read(), 0, True, False)
finally:
    log, sys.stdout = sys.stdout.getvalue(), out
print(json.dumps({'rc': rc, 'reports': reports, 'log': log}))
