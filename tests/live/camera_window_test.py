"""Prove camera PNG encoding from a synthetic D3D11 texture and reject invalid capture targets."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def test(camera, png_test):
    with tempfile.TemporaryDirectory(prefix="ds2vr-camera-") as directory:
        output = Path(directory) / "rejected.png"
        target = [camera, str(os.getpid()), "1"]

        def refused(args, why):
            rejected = subprocess.run([*target, *args, output], capture_output=True, timeout=10,
                                      creationflags=subprocess.CREATE_NO_WINDOW)
            if rejected.returncode == 0 or why not in rejected.stderr or rejected.stdout or output.exists():
                raise AssertionError(f"unexpected result for {args}: {rejected.returncode}, {rejected.stderr!r}")

        refused([], b"EXPECTED_HWND")
        for invalid in ("", "-1", "12x", "18446744073709551616"):
            refused([invalid], b"invalid expected HWND")
        refused(["0"], b"target process is not DS2.exe")

        frame = Path(directory) / "synthetic frame.png"
        saved = subprocess.run([png_test, frame], capture_output=True, timeout=10,
                               creationflags=subprocess.CREATE_NO_WINDOW)
        if saved.returncode:
            raise AssertionError(f"PNG test failed: {saved.returncode}, {saved.stderr!r}")
        if list(Path(directory).iterdir()) != [frame]:
            raise AssertionError("PNG writer left unexpected files in the output folder")


if __name__ == "__main__":
    test(*sys.argv[1:])
