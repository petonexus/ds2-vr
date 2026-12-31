"""Open native reports with an independent reader, including CRCs and the archive directory."""

import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile


def check(folder: Path, mask: int) -> None:
    archive, = folder.iterdir()
    hands, memory = bool(mask & 1), bool(mask & 2)
    assert archive.suffix == ".zip"
    with zipfile.ZipFile(archive) as report:
        assert report.testzip() is None
        names = ["headset.jsonl", "relatorio.txt"]
        if memory:
            names.append("context-x64.bin")
            context = report.read("context-x64.bin")
            assert struct.pack("<Q", 0x1111222233334444) in context  # instruction pointer
            assert struct.pack("<Q", 0x0000000000FEDCBA) in context  # stack pointer
            assert struct.pack("<Q", 0x5555666677778888) not in context  # general register
        assert sorted(report.namelist()) == sorted(names)
        text = report.read("relatorio.txt").decode("utf-8-sig")
        assert "exception 0xc0000005" in text and "version.dll+0x000001ab" in text
        assert "DS2.exe+0x00000987" in text and "22222222" not in text
        assert "display Hz 90" in text and "tracked controllers 2" in text
        assert text.count("stereo startup ") == 15
        for step in ("tracked", "requested", "retry"):
            assert text.count(f"stereo startup {step}\r\n") == 5
        assert "stereo startup submitted" not in text and "stereo startup acquired" not in text
        assert text.count("stereo issue start dynamic 4050") == 5 and text.count("stereo recovered") == 5
        assert "stereo issue return profile" not in text
        assert text.count("image issue shared_dlss") == 5 and "both eyes share" not in text
        assert text.count("fsr stopped ") == text.count("fsr stopped memory") == 5
        assert "FSR refused" not in text and "Missing AMD FSR" not in text
        assert "generated frames: pairs 123, made 246, plain 1" in text
        assert text.count("problem marked ") == 5 and "problem marked 2 " not in text
        assert text.index("problem marked 7 ") < text.index("problem marked 3 ")
        a, b = map(json.loads, report.read("headset.jsonl").splitlines())
        assert a["at"] == 1798323456.125 and a["state"] == "eyes" and a["pairs"] == 121
        assert a["incidents"] == ["problem"] and a["spray_at"] is None and a["spray_worst"] == 42
        assert b == {"at": 1798323458.25, "spray_at": 1, "spray_worst": 45, "on": True}
        assert ("arms_log" in a) == hands and "hands" not in a
        if hands:
            assert a["arms_log"] == {"poses": [[1, -2, 3, None, None]]}
        raw = archive.read_bytes().lower()
        for secret in ("76561198234567890", "8234567", "PrivateName", "StackData", "SecretSave", "SecretPicture", "steam_1",
                       "SplitLogin", "SplitAccount", "SplitPersona", "SplitSecond"):
            assert secret.lower().encode() not in raw and secret.lower().encode("utf-16-le") not in raw


def main() -> None:
    program = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=program.parent) as folder:
        subprocess.run([str(program), folder], check=True)
        for mask in range(4):
            check(Path(folder) / str(mask), mask)


if __name__ == "__main__":
    main()
