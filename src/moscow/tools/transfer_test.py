"""Run FTPS, OpenSSH and Kaliningrad against disposable Moscow disks."""
import argparse
import base64
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import socket

import qemu_test as q

ROOT = Path(q.ROOT)
sys.path.insert(0, str(ROOT / "src/moscow/daemons/bftpd"))
import test_ftps


def command(serial, text):
    serial.command(text)
    return q.clean(serial.output_to_prompt(timeout=60))


def provision(work, disk):
    def fs(op, *args):
        subprocess.run([ROOT / "ussr", ROOT / "src/belarus/belarus.su",
                        op, disk, *args], check=True)

    def put(name, target):
        fs("put", work / name, target)
        fs("chmod", target, "0600")

    test_ftps.fixture(work, 18211)
    fs("mkdir", "/ftp")
    fs("chmod", "/ftp", "0700")
    for name in ("bftpd.conf", "bftpd.key", "bftpd.crt"):
        put(name, "/etc/" + name)
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", work / "host"], check=True)
    put("host", "/etc/ssh_host_ed25519_key")
    # Test-only password on a loopback-only VM with a throwaway host key.
    fs("write", "/etc/sshd.conf", (work / "bftpd.conf").read_text().replace(" 18211 ", " 8080 "))
    fs("chmod", "/etc/sshd.conf", "0600")
    fs("write", "/etc/murmansk.rules", "policy in deny\npolicy out allow\n"
       "allow in tcp 8080\nallow in tcp 18211\nallow in tcp 18212\n")
    fs("write", "/etc/daemons.conf", "sshd\nbftpd\n")


def scp(work, qemu, client_disk):
    key = (work / "host.pub").read_text().split()
    pin = hashlib.sha256(base64.b64decode(key[1])).hexdigest()
    known = work / "known"
    known.write_text("[127.0.0.1]:18094 " + " ".join(key[:2]) + "\n")
    ask = work / "ask"
    ask.write_text("#!/bin/sh\necho local-fixture\n")
    ask.chmod(0o700)
    env = dict(os.environ, SSH_ASKPASS=str(ask), SSH_ASKPASS_REQUIRE="force", DISPLAY="fixture")
    opts = ["-F", "/dev/null", "-o", "StrictHostKeyChecking=yes", "-o",
            f"UserKnownHostsFile={known}", "-o", "NumberOfPasswordPrompts=1"]
    copy = ["scp", "-O", "-P", "18094", *opts]
    remote = "test@127.0.0.1:/copy.bin"
    payload = bytes(range(256)) * 45
    (work / "source").write_bytes(payload)
    subprocess.run(copy + [work / "source", remote], env=env, check=True, timeout=60)
    ssh = ["ssh", "-p", "18094", *opts, "test@127.0.0.1"]
    interrupted = subprocess.run(ssh + ["scp -t /copy.bin"], input=b"C0600 100 file\npartial",
                                 capture_output=True, env=env, timeout=60)
    assert interrupted.returncode == 1 and interrupted.stdout.startswith(b"\0\0"), interrupted
    subprocess.run(copy + [remote, work / "got"], env=env, check=True, timeout=60)
    assert (work / "got").read_bytes() == payload
    print("PASS OpenSSH round trip and interrupted upload", flush=True)

    client = q.Machine(qemu, [(str(client_disk), "raw")], 20998, [], extra=["-cpu", "max"])
    try:
        serial = client.serial
        serial.output_to_prompt(timeout=90)
        for src, dst in [("test@10.0.2.2:/copy.bin", "/local.bin"),
                         ("/local.bin", "test@10.0.2.2:/second.bin")]:
            serial.command(f'kal(st): "--scp" "{src}" "{dst}" 18094 "{pin}"')
            serial.read_until(b"Password: ", timeout=45)
            serial.sock.sendall(b"local-fixture\r")
            out = q.clean(serial.output_to_prompt(timeout=90))
            assert "local-fixture" not in out and command(serial, "print(_): st") == "0", out
        subprocess.run(copy + ["test@127.0.0.1:/second.bin", work / "second"],
                       env=env, check=True, timeout=60)
        assert (work / "second").read_bytes() == payload
        print("PASS Kaliningrad SCP upload and download", flush=True)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--image", default=q.IMAGE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        disk = work / "server.img"
        client = work / "client.img"
        shutil.copyfile(args.image, disk)
        shutil.copyfile(args.image, client)
        provision(work, disk)
        vm = q.Machine(args.qemu, [(str(disk), "raw")], 20997, [],
                       forward=[(18094, 8080), (18211, 18211), (18212, 18212)],
                       extra=["-cpu", "max"])
        try:
            s = vm.serial
            print(q.clean(s.output_to_prompt(timeout=90))[-680:])
            assert "Su Mo Tu We Th Fr Sa" in command(s, "cal():")
            assert "running" in command(s, 'daemon(_): "bftpd restart"')
            print(command(s, 'daemon(_): "sshd status"'))
            print(command(s, 'daemon(_): "bftpd status"'))
            for _ in range(30):
                try:
                    with socket.create_connection(("127.0.0.1", 18211), timeout=5) as probe:
                        if probe.recv(100).startswith(b"220"):
                            break
                except OSError:
                    pass
                time.sleep(.3)
            else:
                raise AssertionError(command(s, 'daemon(_): "bftpd status"'))
            test_ftps.check(18211, work / "bftpd.crt")
            print("PASS Moscow FTPS", flush=True)
            command(s, 'daemon(_): "bftpd stop"')
            scp(work, args.qemu, client)
            assert "600 " in command(s, 'stat(): "/copy.bin"')
            assert "600 " in command(s, 'stat(): "/ftp/binary.dat"')
        finally:
            print(q.clean(b"".join(s.log)[-520:]))
            vm.close()


if __name__ == "__main__":
    main()
