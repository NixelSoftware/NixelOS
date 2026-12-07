#!/usr/bin/env python3
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from disk_layout import MAX_KERNEL_BYTES, STAGE2_LBA


def main():
    with tempfile.TemporaryDirectory(prefix="nixel-services-qemu-") as tmp:
        work = Path(tmp)
        disk, log = work / "test.img", work / "serial.log"
        shutil.copyfile(ROOT / "os.img", disk)

        stage = work / "stage.bin"
        subprocess.run([
            "nasm", "-f", "bin", "-DBOOT_TIMEOUT=0",
            f"-DMAX_KERNEL_BYTES={MAX_KERNEL_BYTES}",
            '-DDEFAULT_BOOTARGS="-debug"',
            str(ROOT / "src/boot/boot_stage2.asm"), "-o", str(stage),
        ], check=True)
        with disk.open("r+b") as image:
            image.seek(STAGE2_LBA * 512)
            image.write(stage.read_bytes())

        command = [
            "qemu-system-i386", "-accel", "tcg", "-smp", "1", "-m", "512M",
            "-vga", "std", "-display", "none", "-monitor", "none",
            "-serial", f"file:{log}", "-no-reboot",
            "-netdev", "user,id=net0", "-device", "e1000,netdev=net0",
            "-drive", f"file={disk},format=raw",
        ]
        process = subprocess.Popen(command, stderr=(work / "qemu-error.log").open("w"))
        text = ""
        try:
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                text = log.read_text(errors="replace") if log.exists() else ""
                if process.poll() is not None:
                    errors = (work / "qemu-error.log").read_text(errors="replace")
                    raise RuntimeError(errors + text[-4000:])
                if "[SVC] cannot" in text:
                    raise RuntimeError(text[-4000:])
                if ("[SVC] started quark" in text and
                        "[NIXINIT] Starting display manager" in text):
                    assert "[SVC] loaded " in text
                    print("PASS: QEMU boot loaded the unit set and started quark")
                    return
                time.sleep(0.2)
            raise RuntimeError("Service boot timed out:\n" + text[-4000:])
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


if __name__ == "__main__":
    main()
