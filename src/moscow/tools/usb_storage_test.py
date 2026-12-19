#!/usr/bin/env python3
"""Flash a disposable QEMU USB disk with China's dd and check the raw bytes."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

from qemu_test import Machine, ROOT, clean


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--port", type=int, default=6233)
    args = parser.parse_args()
    root = Path(ROOT)

    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        system = work / "system.img"
        usb = work / "usb.img"
        fixture = work / "test.iso"
        shutil.copyfile(root / "build/moscow/ussr.img", system)
        # Wrap both bulk rings and end with a short but sector-aligned block.
        image = b"".join(sector.to_bytes(2, "little") + bytes(510)
                         for sector in range(35 * 8 + 1))
        fixture.write_bytes(image)
        untouched = bytes([0xa5]) * (256 * 1024)
        usb.write_bytes(untouched)
        subprocess.run([str(root / "ussr"), "src/belarus/belarus.su",
                        "put", str(system), str(fixture), "/test.iso"],
                       cwd=root, check=True)
        machine = Machine(args.qemu, [(str(system), "raw")], args.port, [], extra=[
            "-device", "qemu-xhci,id=xhci",
            "-drive", f"if=none,id=flash,format=raw,file={usb}",
            "-device", "usb-storage,bus=xhci.0,drive=flash",
        ])

        def say(command, expected):
            machine.serial.command(command)
            actual = clean(machine.serial.output_to_prompt(timeout=60))
            assert actual == expected, (command, expected, actual)

        try:
            boot = clean(machine.serial.output_to_prompt(timeout=60))
            assert "disk:    /dev/sdi, 0 MiB, USB Mass Storage" in boot, boot
            say('dd(_): "if=test.iso" "of=/dev/hda" "bs=4096"',
                "dd: destination must be a whole disk other than the active root or RAM disk")
            say('dd(_): "if=test.iso" "of=/dev/sdi" "bs=4097"',
                "usage: dd if=FILE of=/dev/DISK [bs=BYTES (512..32768, multiple of 512)]")
            say('dd(rc): "if=test.iso" "of=/dev/sdi" "bs=4096"',
                f"{len(image)} bytes written")
            say("print(_): rc", "0")
            say('bread(v): "/dev/sdi" 511 4 1', "")
            say("print(_): v", "[0,1,0,0]")
        finally:
            machine.close()
            machine.proc.wait(timeout=10)

        assert usb.read_bytes() == image + untouched[len(image):]
        print(f"PASS dd flashed and read back {len(image)} bytes on the emulated USB disk")


if __name__ == "__main__":
    main()
