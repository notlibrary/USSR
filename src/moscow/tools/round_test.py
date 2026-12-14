"""Test the packaged ROUND service on a disposable Moscow disk."""
import argparse
import http.client
from pathlib import Path
import shutil
import ssl
import subprocess
import tempfile
import time

import qemu_test as q

ROOT = Path(q.ROOT)
CERT = ROOT / "tests/ryazan/localhost.cert.pem"
KEY = ROOT / "tests/ryazan/localhost.key.pem"


def command(vm, text, expected):
    vm.serial.command(text)
    output = q.clean(vm.serial.output_to_prompt(timeout=60))
    if expected not in output:
        raise AssertionError((text, output))


def request(method, path, expected, body=None, headers=None):
    ctx = ssl.create_default_context(cafile=str(CERT))
    conn = http.client.HTTPSConnection("127.0.0.1", 18443, context=ctx, timeout=45)
    try:
        conn.request(method, path, body, headers or {})
        response = conn.getresponse()
        data = response.read()
        if response.status != expected:
            raise AssertionError((response.status, path, data[:500]))
        return data
    finally:
        conn.close()


def check(vm):
    time.sleep(1)
    command(vm, 'daemon(_): "round status"', "round is running")
    if b"MoscowDubna" not in request("GET", "/board/prog/res/1", 200):
        raise AssertionError("missing post")


def test(args, work):
    disk = work / "round.img"
    shutil.copyfile(args.image, disk)

    def fs(op, *paths):
        return subprocess.check_output([ROOT / "ussr", ROOT / "src/belarus/belarus.su",
                                        op, disk, *paths], text=True)

    def boot():
        return q.Machine(args.qemu, [(str(disk), "raw")], 21051, [],
                         forward=[(18443, 443)], memory=1536, extra=["-cpu", "max"])

    fs("put", CERT, "/home/ted/forum/fullchain.pem")
    fs("put", KEY, "/home/ted/forum/privkey.pem")
    vm = boot()
    try:
        vm.serial.output_to_prompt(timeout=90)
        command(vm, 'round_deploy(_): 443 "/home/ted/missing"', "no PEM pair")
        command(vm, "round_deploy(_):", "using /home/ted/forum/fullchain.pem")
        time.sleep(1)
        request("GET", "/board/", 200)
        request("GET", "/board/static/novgorod.css", 200)
        fields = dict(board="prog", thread="0", subject="hello", text="MoscowDubna", website="")
        body = "".join(f'--test\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'
                       for k, v in fields.items()) + "--test--\r\n"
        request("POST", "/board/post", 303, body, {"Content-Type": "multipart/form-data; boundary=test"})
        command(vm, 'daemon(_): "round stop"', "round is stopped")
        command(vm, 'daemon(_): "round status"', "round is stopped")
        command(vm, 'daemon(_): "round start"', "round is running")
        check(vm)
    finally:
        vm.close()
        vm.proc.wait(timeout=10)
    if "posts.kv" not in fs("ls", "/var/round") or fs("ls", "/var/round/posts").strip():
        raise AssertionError("expected Dubna storage only")
    config = work / "daemons.conf"
    config.write_text("crond\nround\n")
    fs("put", config, "/etc/daemons.conf")
    vm = boot()
    try:
        vm.serial.output_to_prompt(timeout=90)
        check(vm)
    finally:
        vm.close()
        vm.proc.wait(timeout=10)
    # An installed machine can sit at the account prompt indefinitely.
    fs("put", config, "/etc/install.uno")
    disabled = work / "passwd"
    disabled.write_text("ted:ted:!:!\n")
    fs("put", disabled, "/etc/passwd")
    vm = boot()
    try:
        startup = vm.serial.read_until(b"login: ", timeout=60)
        if b"serving /board" not in startup:
            vm.serial.read_until(b"serving /board", timeout=30)
        if b"MoscowDubna" not in request("GET", "/board/prog/res/1", 200):
            raise AssertionError("missing post at login")
        request("POST", "/board/post", 303, body.replace("MoscowDubna", "BeforeLogin"),
                {"Content-Type": "multipart/form-data; boundary=test"})
        if b"BeforeLogin" not in request("GET", "/board/prog/res/2", 200):
            raise AssertionError("unable to post at login")
    finally:
        vm.close()
        vm.proc.wait(timeout=10)
    print("PASS Moscow ROUND HTTPS, Dubna posts, daemon control and boot")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--image", default=q.IMAGE)
    with tempfile.TemporaryDirectory() as tmp:
        test(parser.parse_args(), Path(tmp))
