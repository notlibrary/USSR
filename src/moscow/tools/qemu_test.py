#!/usr/bin/env python3
"""Boots build/moscow/ussr.img in QEMU and drives the Rush shell.

    python src/moscow/tools/qemu_test.py [--qemu PATH] [--transcript FILE]
                                         [--accel whpx|kvm] [--no-usb] [--no-mbl]
                                         [--no-novgorod] [--no-install]
                                         [--no-sata] [--no-uefi]

QEMU runs headless with the first serial port on a local TCP socket.
The script waits for each "russia> " prompt (the PS1 Moscow sets), types
a line of USSR into Rush (src/russia/rush.su), and checks its output.
The checks cover USSR syntax, Belarus file commands and btrees.

Then the bundled Mbl editor writes a note,
checked on the serial line and in the VGA text memory (read through the
QEMU monitor); halt(_): stops the machine and the next boot finds the
note on the disk and opens it again (--no-mbl skips this).

Then the network: Novgorod, the forum (src/novgorod/novgorod.su), runs
from its source over Moscow's TCP/IP stack with a port of this machine
forwarded to it, its posts in a Dubna KV store (--kvdb); the script reads
its pages and posts to it, and after the next boot Novgorod serves the
post again from the store (--no-novgorod skips this).

Then TLS: Moscow, a client through Ryazan and BearSSL (/lib/tls.so,
loaded by the kernel's ELF loader), fetches a page from an HTTPS server
on this machine, and Novgorod serves HTTPS, its certificate checked by
this script (--no-tls skips this).

Then it installs: a second boot with an empty qcow2 virtual hard disk
as /dev/hdb runs install(_):, answers its questions, and a third boot
starts from that disk alone and checks what the installer put there.
Then the same onto a disk on QEMU's AHCI controller, /dev/sda, booted
alone from it after (--no-sata skips this).

Then UEFI: the ISO under OVMF, UEFI firmware for QEMU (its edk2 file next
to QEMU, or /usr/share/OVMF): BOOTX64.EFI loads Moscow, whose root is the
image in memory and whose console is the framebuffer; Kremlin runs and
gives the screen back (--no-uefi skips this). The xHCI tests also boot a
minimal UEFI image with PS/2 disabled and exercise a USB mouse in Kremlin
when the ISO is available. Use --xhci-only to run just the xHCI tests.
Prints PASS or FAIL per check and exits nonzero on any failure.
"""
import argparse
import functools
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import ssl
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer, SimpleHTTPRequestHandler, ThreadingHTTPServer
import urllib.error
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
IMAGE = os.path.join(ROOT, "build", "moscow", "ussr.img")
ISO = os.path.join(ROOT, "build", "moscow", "ussr.iso")
PROMPT = b"russia> "
ACCEL = None            # --accel: QEMU's -accel (whpx, kvm), else TCG

# Each command and the expected output from Rush on Moscow.
CHECKS = [
    ('kvh(_):', r"KHV needs bare-metal Moscow with AMD-V and nested paging\."),
    ('khv(kh): "host" print(_): kh', r"-[123]"),
    ('khv(kh): "start" "demo" print(_): kh', r"requires bare-metal Moscow with AMD-V and NPT"),
    ('print(_): "hello, Moscow"', r"hello, Moscow"),
    ("foo(r): x [ set(r): {x * x} ]", r""),
    ("foo(z): 7", r""),
    ("print(_): z", r"49"),
    ("set(shell_cell): 12!", r""),
    ("print(_): shell_cell?", r"12"),
    ("set(i): 0", r""),
    ("while(_): {i < 3} [ print(_): i set(i): {i + 1} ]", r"0\n1\n2"),
    ("set(t): 0", r""),
    ("set(k): 1", r""),
    ("while(_): {k <= 100} [ set(t): {t + k} set(k): {k + 1} ]", r""),
    ('if(_): {t = 5050} [ print(_): "sum ok" ] else(_): [ print(_): "bad" ]', r"sum ok"),
    ('concat(s): "Mos" "cow"', r""),
    ("print(_): s", r"Moscow"),
    ('struct(P): "x:number" "y:string"', r""),
    ('new(p): "P" 3 "q"', r""),
    ("print(_): p", r"P\{x=3,y=`q`\}"),
    ('getf(v): p "y"', r""),
    ("print(_): v", r"q"),
    ('vec(w): ""', r""),
    ("push(_): w 1", r""),
    ('push(_): w "two"', r""),
    ("print(_): w", r"\[1,`two`\]"),
    ("encode(e): w", r""),
    ("print(_): e", r"\[1,`two`\]"),
    ('decode(d): "[1,`a`,2.5]"', r""),
    ("print(_): d", r"\[1,`a`,2\.5\]"),
    ("print(_): {7 / 2}", r"3\.5"),
    ("print(_): {1 / 0}", r"USSR VM: division by zero \(ip \d+\)"),
    ("nosuch(_): 1", r"USSR: unknown command 'nosuch' \(not in the Moscow runtime\)"),
    # the btree container
    ("btree(bt):", r""),
    ('btput(_): bt "moscow" 1', r""),
    ('btput(_): bt "kiev" 2', r""),
    ("btput(_): bt 7 3", r""),
    ("print(_): bt", r"\[\[7,3\],\[`kiev`,2\],\[`moscow`,1\]\]"),
    ('btfloor(fl): bt "minsk"', r""),
    ("print(_): fl", r"kiev"),
    ("btlen(bn): bt", r""),
    ("print(_): bn", r"3"),
    # the kernel's commands, called directly by Rush
    ("uptime(_):", r"up \d+ s"),
    # the shell keeps its history in $HOME/.ussr_history, HOME being /
    ("ls(_):", r"- +\d+  \.ussr_history\nd +\d+  bin\nd +\d+  boot\nd +\d+  etc\n(d +\d+  home\n)?d +\d+  lib\nd +\d+  src(\nd +\d+  tmp)?"),
    ('ls(_): "/bin"', r"(?m)(?=[\s\S]*^- +\d+ +belarus\.ru$)-[^\n]*(?:\n-[^\n]*)*"),
    ('cat(_): "/etc/hostname"', r"moscow-install"),
    ('writefile(_): "/home/notes.txt" "Belarus in Moscow"', r""),
    ('readfile(n): "/home/notes.txt"', r""),
    ("print(_): n", r"Belarus in Moscow"),
    # Up recalls the last line from the history: the shell reads keys raw
    ("\x1b[A", r"Belarus in Moscow"),
    # files by handle
    ('open_file(h): "/home/log.txt" "w"', r""),
    ('write_file(_): h "one\\ntwo\\r\\n"', r""),
    ('write_file(_): h "three"', r""),
    ("close_file(_): h", r""),
    ('open_file(h): "/home/log.txt" "a"', r""),
    ('write_file(_): h "!"', r""),
    ("close_file(_): h", r""),
    ('open_file(h): "/home/log.txt" "rb"', r""),
    ("read_line(a): h", r""),
    ("read_line(b): h", r""),
    ("read_line(c): h", r""),
    ("read_line(d): h", r""),
    ("close_file(_): h", r""),
    ("print(_): a", r"one"),
    ("print(_): b", r"two"),
    ("print(_): c", r"three!"),
    ("typeof(t): d", r""),
    ("print(_): t", r"null"),
    ('open_file(h): "/home/none.txt" "r"', r""),
    ("print(_): h", r"-1"),
    ('file_exists(f): "/boot/moscow.ru"', r""),
    ("print(_): f", r"true"),
    ('file_exists(f): "/dev/hda"', r""),
    ("print(_): f", r"true"),
    ("df(_):", r"root: /dev/hda\nlabel ussr-install, uuid \w+\nsize 92 MiB, free [\d.]+ MiB; starts at sector 8192, root directory in inode \d+"),
    ("fsck(_):", r"\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to 2"),
    # russia.ru is 216 blocks: its block map has outgrown the inode
    ('run(st): "belarus" "fsck" "/dev/hda"', r"\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to \d+"),
    ('run(st): "stalin" "show" "/dev/hda"',
     r"Disk /dev/hda: 96 MiB, 196608 sectors of 512 bytes\nTable: MBR.*\n#.*\n1\* +8192 +196607 +188416 +92 MiB +belarus +belarus +ussr-install\nFree: 1\.\.8191 \(4 MiB\)"),
    ("print(_): st", r"0"),
    # the network
    ("net(_):", r"e1000 52:54:00:12:34:56, 10\.0\.2\.15/24 \(DHCP\), gateway 10\.0\.2\.2"),
    ('ping(n): "10.0.2.2" 2', r"reply from 10\.0\.2\.2: seq 1, \d+ ms\nreply from 10\.0\.2\.2: seq 2, \d+ ms\n2 sent, 2 answered"),
    ("print(_): n", r"2"),
    # the DHCP client: the lease, renewed, given back and taken again
    ("dhcp(_):", r"10\.0\.2\.15 from 10\.0\.2\.2, lease 86400s, renews in 43\d\d\ds, ends in 86\d\d\ds"),
    ('dhcp(d): "renew"', r"ack\n10\.0\.2\.15 from 10\.0\.2\.2, lease 86400s, renews in 43200s, ends in 86400s"),
    ("print(_): d", r"\[`bound`,`10\.0\.2\.15`,`10\.0\.2\.2`,86400,86400\]"),
    ('dhcp(_): "release"', r"no lease: the address was given back"),
    ("net(_):", r"e1000 52:54:00:12:34:56, 0\.0\.0\.0/24 \(released\), gateway 10\.0\.2\.2"),
    ('dhcp(_): "release"', r"no lease to give back\nno lease: the address was given back"),
    ('dhcp(_): "renew"', r"new\n10\.0\.2\.15 from 10\.0\.2\.2, lease 86400s, renews in 43200s, ends in 86400s"),
    ('dhcp(_): "sideways"', r"dhcp: renew or release, not sideways\n10\.0\.2\.15 from (.|\n)*"),
    ('ping(n): "10.0.2.2" 1', r"reply from 10\.0\.2\.2: seq 1, \d+ ms\n1 sent, 1 answered"),
    # Murmansk, the firewall
    ("fw(_):", r"policy in deny, out allow\n1\. allow in icmp   \(0 hits\)\n2\. allow in tcp 8080   \(0 hits\)\n3\. allow in tcp 8443   \(0 hits\)\n\d+ packets dropped(; the last:(\n  .*)+)?"),
    ('fw(_): "deny out icmp to 10.0.2.2"', r"(.|\n)*4\. deny out icmp to 10\.0\.2\.2   \(0 hits\)(.|\n)*"),
    ('ping(n): "10.0.2.2" 1', r"ping 10\.0\.2\.2: Murmansk denies it \(fw\(_\): lists the rules\)"),
    ('fw(_): "delete 4"', r"(.|\n)*3\. allow in tcp 8443(.|\n)*"),
    ('fw(_): "allow sideways"', r"fw: in or out, not sideways\n(.|\n)*"),
    ('ping(n): "10.0.2.2" 1', r"reply from 10\.0\.2\.2: seq 1, \d+ ms\n1 sent, 1 answered"),
    # C libraries: /lib/ctest.so through the runtime's ELF loader
    ('run(st): "/src/ussr/tests/cffi_moscow_test.su"', r"(PASS [^\n]*\n){16}PASS [^\n]*"),
    # regular expressions: the NASM engine, with the list ussr's C one passes
    ('run(st): "/src/ussr/tests/regex_test.su"', r"(PASS [^\n]*\n)+regex: all passed"),
    ("print(_): st", r"0"),
    (r're_test(b): "(" "x"', r"USSR: re_test: bad pattern: missing \)"),
    (r're_test(b): ")" "x"', r"USSR: re_test: bad pattern: unmatched \)"),
    (r're_test(b): "a)" "x"', r"USSR: re_test: bad pattern: unmatched \)"),
    (r're_test(b): "[a" "x"', r"USSR: re_test: bad pattern: missing \]"),
    (r're_test(b): "*a" "x"', r"USSR: re_test: bad pattern: nothing to repeat"),
    (r're_test(b): "+" "x"', r"USSR: re_test: bad pattern: nothing to repeat"),
    (r're_test(b): "?" "x"', r"USSR: re_test: bad pattern: nothing to repeat"),
    (r're_test(b): "a**" "x"', r"USSR: re_test: bad pattern: nothing to repeat"),
    (r're_test(b): "a{2}{3}" "x"', r"USSR: re_test: bad pattern: nothing to repeat"),
    (r're_test(b): "(a)\\1" "x"', r"USSR: re_test: bad pattern: backreferences are not supported"),
    (r're_test(b): "(?=a)" "x"', r"USSR: re_test: bad pattern: of \(\? only \(\?: is supported"),
    (r're_test(b): "\\q" "x"', r"USSR: re_test: bad pattern: unknown escape"),
    (r're_test(b): "\\" "x"', r"USSR: re_test: bad pattern: \\ at the end"),
    (r're_test(b): "\\xZ" "x"', r"USSR: re_test: bad pattern: \\x takes two hex digits"),
    (r're_test(b): "[z-a]" "x"', r"USSR: re_test: bad pattern: bad range"),
    (r're_test(b): "a{3,2}" "x"', r"USSR: re_test: bad pattern: bad \{n,m\}"),
    (r're_test(b): "a{1001}" "x"', r"USSR: re_test: bad pattern: bad \{n,m\}"),
    (r're_test(b): "(a{1000}){1000}" "x"', r"USSR: re_test: bad pattern: too big"),
    ('re_replace(s): "(\\\\w+)" "hello world" "<\\\\1>"', r""),
    ("print(_): s", r"<hello> <world>"),
    # a program's C code runs in ring 3: its own memory is fine, the
    # kernel's page tables and cli are not; the kernel goes on
    ('run(st): "/src/ussr/tests/moscow_ring3.su" "own"', r"ring3: moscow_ticks answers\nring3: its own memory is its own"),
    ("print(_): st", r"0"),
    ('run(st): "/src/ussr/tests/moscow_ring3.su" "poke"',
     r"ring3: moscow_ticks answers\nring3: its own memory is its own\nring3: writing the kernel's page tables\n"
     r"USSR runtime: page fault at 0x0+1000\n"
     r"USSR runtime: C code in ring 3 stopped: exception 14, rip 0x[0-9a-f]+, address 0x0+1000\n"
     r"USSR: c_call: the C code broke the rules of ring 3 and was stopped\n"
     r"USSR VM: execution failed \(ip \d+\)"),
    ("print(_): st", r"1"),
    ('run(st): "/src/ussr/tests/moscow_ring3.su" "cli"',
     r"ring3: moscow_ticks answers\nring3: its own memory is its own\nring3: interrupts off\n"
     r"USSR runtime: C code in ring 3 stopped: exception 13, rip 0x[0-9a-f]+, address 0x[0-9a-f]+\n"
     r"USSR: c_call: the C code broke the rules of ring 3 and was stopped\n"
     r"USSR VM: execution failed \(ip \d+\)"),
    ("print(_): st", r"1"),
    ('ls(_): "/etc"', r"(.*\n)*-  +\d+  murmansk\.rules(\nd +\d+  ssl)?"),
    ('localtime(t): 1793535166', r""),
    ("print(_): t", r"\[2026,11,1,12,12,46,0,304\]"),
    ("mem(m):", r"heap \d+ KiB, free \d+ KiB"),
    ("cpu(_):", r"\S.*"),
    ("uname(_):", r"USSR Moscow amd64"),
    ('getenv(g): "USER"', r""),
    ("print(_): g", r"ted"),
    ('run(st): "nothing.ru"', r"USSR runtime: no file 'nothing\.ru' in the boot image"),
    ("print(_): st", r"127"),
]
# setenv changes the prompt; Ctrl-D ends the shell and the kernel halts

# the installer's questions and the answers given
INSTALL_TEST_PASSWORD = "moscow-test-passphrase"

LICENSE_PROMPT = b"Type yes to accept the license agreement [no]: "

ANSWERS = [
    (LICENSE_PROMPT, "yes"),
    (b"Install onto [/dev/hdb]: ", ""),
    (b"Choose [1]: ", ""),
    (b"or max [max]: ", ""),
    (b"File system label [ussr]: ", "comrade"),
    (b"Host name [moscow]: ", "kremlin"),
    (b"What to copy [1]: ", ""),
    (b"Type yes to go ahead [no]: ", "yes"),
]


def login(serial, name="ted", password=INSTALL_TEST_PASSWORD, first_boot=False):
    boot = ""
    if first_boot:
        boot = clean(serial.read_until(b"Master admin username [ted]: ", timeout=120)) + "\n"
        serial.command(name)
        for prompt in (b"New password: ", b"Repeat password: "):
            serial.read_until(prompt, timeout=60)
            serial.sock.sendall(password.encode() + b"\r")
    boot += clean(serial.read_until(b"login: ", timeout=120))
    serial.command(name)
    serial.read_until(b"Password: ", timeout=30)
    serial.sock.sendall(password.encode() + b"\r")
    return boot


# sendkey names of the characters the GUI checks type
SENDKEY = {" ": "spc", "-": "minus", "(": "shift-9", ")": "shift-0", "_": "shift-minus",
           ":": "shift-semicolon", '"': "shift-apostrophe", ".": "dot",
           "/": "slash", "\n": "ret"}


def pixel(shot, x, y):
    w, h, rgb = shot
    i = (y * w + x) * 3
    return tuple(rgb[i:i + 3])


def find_qemu(given):
    if given:
        return given
    for name in ("qemu-system-x86_64", "qemu-system-x86_64.exe"):
        path = shutil.which(name)
        if path:
            return path
    path = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
    return path if os.path.exists(path) else "qemu-system-x86_64"


def find_qemu_img(qemu):
    near = os.path.join(os.path.dirname(qemu), "qemu-img" + (".exe" if qemu.endswith(".exe") else ""))
    if os.path.exists(near):
        return near
    return shutil.which("qemu-img") or "qemu-img"


class Serial:
    def __init__(self, sock, log):
        self.sock = sock
        self.buf = b""
        self.log = log

    def read_until(self, marker, timeout=20.0):
        end = time.time() + timeout
        while marker not in self.buf:
            left = end - time.time()
            if left <= 0:
                raise TimeoutError("waiting for %r; got %r" % (marker, self.buf[-300:]))
            self.sock.settimeout(left)
            try:
                data = self.sock.recv(4096)
            except socket.timeout:
                continue
            if not data:
                raise EOFError("serial closed; got %r" % self.buf[-300:])
            self.log.append(data)
            self.buf += data
        i = self.buf.index(marker) + len(marker)
        out, self.buf = self.buf[:i], self.buf[i:]
        return out

    def command(self, line):
        self.sock.sendall(line.encode() + b"\r")
        echoed = self.read_until(b"\r\n")      # the echo of the line
        return echoed

    def output_to_prompt(self, timeout=20.0):
        out = self.read_until(PROMPT, timeout)
        return out[:-len(PROMPT)]


def clean(data):
    return data.decode("utf-8", "replace").replace("\r\n", "\n").rstrip("\n")


class Machine:
    """QEMU with the given disks (path, format), COM1 on a socket."""

    def __init__(self, qemu, disks, port, log, monitor=None, forward=(), cdrom=None,
                 sata=(), extra=(), memory=2048):
        cmd = [qemu, "-display", "none", "-no-reboot", "-m", str(memory),
               "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
               "-serial", "tcp:127.0.0.1:%d,server=on,wait=on" % port]
        if monitor:
            cmd += ["-monitor", "tcp:127.0.0.1:%d,server=on,wait=off" % monitor]
        # an e1000 on QEMU's user network (10.0.2.0/24), with host ports
        # forwarded to the guest's
        netdev = "user,id=n0" + "".join(",hostfwd=tcp:127.0.0.1:%d-:%d" % f for f in forward)
        cmd += ["-netdev", netdev, "-device", "e1000,netdev=n0"]
        if ACCEL:
            cmd += ["-accel", ACCEL]
        for i, (path, fmt) in enumerate(disks):
            cmd += ["-drive", "format=%s,index=%d,media=disk,file=%s" % (fmt, i, path)]
        # disks on an AHCI controller: /dev/sda, /dev/sdb ... in Moscow
        if sata:
            cmd += ["-device", "ahci,id=ahci"]
        for i, (path, fmt) in enumerate(sata):
            cmd += ["-drive", "id=sata%d,if=none,format=%s,file=%s" % (i, fmt, path),
                    "-device", "ide-hd,drive=sata%d,bus=ahci.%d" % (i, i)]
        if cdrom:
            cmd += ["-cdrom", cdrom, "-boot", "d"]
        cmd += list(extra)
        self.proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        sock = None
        for _ in range(100):
            try:
                sock = socket.create_connection(("127.0.0.1", port), timeout=1)
                break
            except OSError:
                time.sleep(0.1)
        if sock is None:
            self.proc.kill()
            raise EOFError("cannot connect to QEMU's serial port")
        self.serial = Serial(sock, log)
        self.monitor = None
        if monitor:
            self.monitor = Serial(socket.create_connection(("127.0.0.1", monitor), timeout=5), [])
            self.monitor.read_until(b"(qemu) ")

    def screen(self):
        """The VGA text screen through the monitor: 25 rows of
        (text, attributes), the text in code page 437."""
        self.monitor.sock.sendall(b"xp /2000hx 0xb8000\n")
        out = self.monitor.read_until(b"(qemu) ", timeout=20).decode("latin-1")
        cells = [int(w, 16) for line in out.splitlines() if ": 0x" in line
                 for w in line.split(":", 1)[1].split()]
        rows = []
        for r in range(25):
            row = cells[r * 80:(r + 1) * 80]
            rows.append((bytes(c & 0xff for c in row).decode("cp437"),
                         [c >> 8 for c in row]))
        return rows

    def monitor_command(self, line, timeout=60):
        self.monitor.sock.sendall(line.encode() + b"\n")
        return self.monitor.read_until(b"(qemu) ", timeout=timeout).decode("latin-1")

    def pixels(self, work):
        """The screen as the monitor dumps it: (width, height, RGB bytes)."""
        path = os.path.join(work, "screen.ppm")
        if os.path.exists(path):
            os.remove(path)
        self.monitor_command("screendump " + path.replace("\\", "/"))
        for _ in range(50):
            if os.path.exists(path) and os.path.getsize(path) > 15:
                break
            time.sleep(0.1)
        with open(path, "rb") as f:
            data = f.read()
        magic, size, depth, rest = data.split(b"\n", 3)
        w, h = (int(x) for x in size.split())
        return w, h, rest

    def keys(self, text, hold_ms=None):
        """Types text on the emulated keyboard (QEMU's sendkey)."""
        for ch in text:
            name = SENDKEY.get(ch)
            if name is None:
                name = "shift-" + ch.lower() if ch.isupper() else ch
            if hold_ms is None:
                self.monitor_command("sendkey " + name)
                time.sleep(0.05)
            else:
                self.monitor_command("sendkey %s %d" % (name, hold_ms))
                time.sleep((hold_ms + 30) / 1000)

    def close(self):
        if self.proc.poll() is None:
            self.proc.kill()
        self.serial.sock.close()
        if self.monitor:
            self.monitor.sock.close()


def usb_boot(qemu, disk, work, port, log, check):
    """Boot the raw image as a Legacy BIOS USB disk; its root should be RAM."""
    usb = os.path.join(work, "ussr-usb.img")
    shutil.copyfile(disk, usb)
    m = Machine(qemu, [], port, log, extra=[
        "-usb",
        "-drive", "if=none,id=usbroot,format=raw,file=" + usb,
        "-device", "usb-storage,drive=usbroot",
        "-boot", "order=c",
    ])
    try:
        boot = clean(m.serial.output_to_prompt(timeout=60))
        check("Legacy BIOS boots the USB disk",
              "USSR Unified Shell Script REPL" in boot, boot)
        check("USB boot mounts the Belarus root from RAM",
              re.search(r"root:    /dev/ram from sector \d+, Belarus 'ussr-install'", boot) is not None,
              boot)
        m.serial.command('writefile(_): "/home/usb-ram.txt" "volatile"')
        m.serial.output_to_prompt()
        m.serial.command('readfile(v): "/home/usb-ram.txt"\nprint(_): v')
        got = clean(m.serial.output_to_prompt())
        check("USB RAM root accepts writes", got == "volatile", repr(got))
    except (TimeoutError, EOFError) as e:
        check("Legacy BIOS USB boot conversation", False, str(e))
    finally:
        m.close()
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--qemu")
    ap.add_argument("--transcript")
    ap.add_argument("--port", type=int, default=45321)
    ap.add_argument("--no-uefi", action="store_true",
                    help="skip UEFI (OVMF) boots")
    ap.add_argument("--xhci-only", action="store_true",
                    help="run only the UEFI xHCI input tests")
    ap.add_argument("--no-usb", action="store_true",
                    help="no Legacy BIOS boot from a USB mass-storage disk")
    ap.add_argument("--no-sata", action="store_true",
                    help="no install onto a SATA (AHCI) disk and boot from it")
    ap.add_argument("--no-install", action="store_true",
                    help="no install onto a second disk")
    ap.add_argument("--no-mbl", action="store_true",
                    help="no editing with Mbl across a reboot")
    ap.add_argument("--no-novgorod", action="store_true",
                    help="no Novgorod over the network")
    ap.add_argument("--no-tls", action="store_true",
                    help="no TLS client and HTTPS server")
    ap.add_argument("--no-tasks", action="store_true",
                    help="no programs as tasks side by side")
    ap.add_argument("--no-native", action="store_true",
                    help="no Linux programs in ring 3")
    ap.add_argument("--no-ural", action="store_true",
                    help="no package install with ural over HTTPS")
    ap.add_argument("--no-cd", action="store_true",
                    help="no boot from the ISO")
    ap.add_argument("--no-gui", action="store_true",
                    help="no Kremlin, Mbltishi and Tver on the framebuffer")
    ap.add_argument("--accel", help="QEMU accelerator: whpx (Windows), kvm (Linux)")
    args = ap.parse_args()
    global ACCEL
    ACCEL = args.accel
    sys.stdout.reconfigure(errors="backslashreplace")
    qemu = find_qemu(args.qemu)
    log = []
    failures = 0

    def check(label, ok, detail=""):
        nonlocal failures
        print("%s %s" % ("PASS" if ok else "FAIL", label))
        if not ok:
            failures += 1
            if detail:
                print(detail)

    if args.xhci_only:
        with tempfile.TemporaryDirectory(prefix="moscow_xhci_") as work:
            ran = uefi_xhci(qemu, work, args.port, log, check, desktop=not args.no_gui)
        if args.transcript:
            with open(args.transcript, "wb") as f:
                f.write(b"".join(log))
        return int(bool(failures)) if ran else 2

    if not os.path.exists(IMAGE):
        print("no %s: run make -f moscow.mk first" % IMAGE)
        return 2
    # a copy, so the checks' writes leave the built disk as it was
    work = tempfile.mkdtemp(prefix="moscow_test_")
    disk = os.path.join(work, "ussr.img")
    shutil.copyfile(IMAGE, disk)

    # --- 1. the shell on the install disk
    m = Machine(qemu, [(disk, "raw")], args.port, log, monitor=args.port + 1)
    serial = m.serial
    try:
        boot = clean(serial.output_to_prompt(timeout=60))
        check("boot reaches the russia prompt",
              "USSR runtime: NASM VM for amd64, running moscow.ru" in boot
              and "moscow: starting rush.ru" in boot
              and "USSR Unified Shell Script REPL" in boot, boot)
        check("kernel lists the image",
              "image:   ussr_rt.bin moscow.ru russia.ru rush.ru" in boot, boot)
        check("kernel mounts the Belarus root",
              "root:    /dev/hda from sector 8192, Belarus 'ussr-install'" in boot, boot)
        check("the network card gets an address from DHCP",
              "net:     e1000 52:54:00:12:34:56, 10.0.2.15/24 (DHCP), gateway 10.0.2.2" in boot, boot)
        check("Murmansk loads its rules",
              "fw:      Murmansk, 3 rules from /etc/murmansk.rules; in deny, out allow" in boot, boot)
        m.keys('print(_): "keyboard-ok"\n')
        try:
            got = clean(serial.output_to_prompt(timeout=20))
        except (TimeoutError, EOFError):
            got = ""
        check("Legacy BIOS keyboard input reaches the shell",
              "keyboard-ok" in got, repr(got))
        for line, want in CHECKS:
            serial.command(line)
            got = clean(serial.output_to_prompt())
            check(repr(line), re.fullmatch(want, got) is not None,
                  "  got: %r\n  want: %s" % (got, want))
        serial.command('setenv(_): "PS1" "moscow$ "')
        got = clean(serial.read_until(b"moscow$ ")[:-len(b"moscow$ ")])
        check("setenv PS1 changes the prompt", got == "", repr(got))
        serial.sock.sendall(bytes([4]))
        got = clean(serial.read_until(b"system halted", timeout=20))
        check("Ctrl-D ends the shell, the kernel halts",
              got.endswith("moscow: the shell has exited; system halted"), repr(got))
        try:
            code = m.proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            code = None
        # isa-debug-exit: writing 0 gives exit status 1
        check("QEMU exits through isa-debug-exit", code == 1, "exit status %r" % code)
    except (TimeoutError, EOFError) as e:
        check("serial conversation", False, str(e))
    finally:
        m.close()

    if not args.no_usb:
        failures += usb_boot(qemu, disk, work, args.port + 110, log, check)

    if not args.no_mbl:
        mbl(qemu, disk, args.port + 10, log, check)
    if not args.no_novgorod:
        firewall(qemu, disk, args.port + 30, log, check)
        novgorod(qemu, disk, args.port + 20, log, check)
    if not args.no_tls:
        secure(qemu, disk, args.port + 40, log, check)
    if not args.no_tasks:
        tasks(qemu, disk, args.port + 60, log, check)
    if not args.no_native:
        native(qemu, disk, args.port + 70, log, check)
    if not args.no_ural:
        ural(qemu, disk, args.port + 80, log, check)
    if not args.no_gui:
        gui(qemu, disk, work, args.port + 50, log, check)
    if not args.no_cd:
        failures += cd_boot(qemu, work, args.port + 90, log, check)
    if not args.no_install:
        failures += install(qemu, disk, work, args.port + 1, log, check, desktop=not args.no_gui)
    if not args.no_sata:
        sata(qemu, disk, work, args.port + 95, log, check)
    if not args.no_uefi:
        uefi(qemu, work, args.port + 100, log, check)
        if not args.no_mbl:
            mbl_uefi(qemu, work, args.port + 130, log, check, desktop=not args.no_gui)
        uefi_xhci(qemu, work, args.port + 120, log, check, desktop=not args.no_gui)

    if args.transcript:
        with open(args.transcript, "wb") as f:
            f.write(b"".join(log))
    shutil.rmtree(work, ignore_errors=True)
    print("%d failed" % failures)
    return 1 if failures else 0


NOTE = ["Moscow, 2 November 2026: written in Mbl, kept on Belarus.",
        "Привет из Москвы"]


def mbl_frame(serial, timeout=120.0):
    """Reads one screen Mbl draws, up to the cursor's final position;
    returns its status line."""
    serial.read_until(b"\x1b[7m", timeout)
    status = serial.read_until(b"\x1b[0m\x1b[K\x1b[", timeout)
    serial.read_until(b"H", timeout)
    return status[:-len(b"\x1b[0m\x1b[K\x1b[")].decode("utf-8", "replace")


def mbl(qemu, disk, port, log, check):
    """Writes a note with Mbl, halts, and finds the note after reboot."""
    m = Machine(qemu, [(disk, "raw")], port, log, monitor=port + 1)
    serial = m.serial
    try:
        serial.output_to_prompt(timeout=60)
        serial.command('Mbl(st): "/home/diary.txt"')
        status = mbl_frame(serial)
        check("Mbl starts on a new file", status.startswith(" NORMAL  /home/diary.txt"), repr(status))
        # Mbl reads the byte after ESC (is it an arrow key?): h, a move,
        # lets it go back to normal mode
        keys = "i" + NOTE[0] + "\r" + NOTE[1] + "\x1bh"
        serial.sock.sendall(keys.encode())
        while "NORMAL" not in status or "[+]" not in status:
            status = mbl_frame(serial)
        rows = m.screen()
        check("VGA: the first line of the note", rows[0][0].rstrip() == NOTE[0], repr(rows[0][0]))
        check("VGA: a UTF-8 character a cell", rows[1][0].rstrip() == "■■■■■■ ■■ ■■■■■■", repr(rows[1][0]))
        check("VGA: ~ past the end", rows[2][0].rstrip() == "~" and rows[23][0].rstrip() == "~",
              repr([rows[2][0], rows[23][0]]))
        check("VGA: the status line, reversed", rows[24][0].startswith(" NORMAL  /home/diary.txt [+]")
              and rows[24][1][0] == 0x70 and rows[0][1][0] == 0x07,
              "%r %x %x" % (rows[24][0], rows[24][1][0], rows[0][1][0]))
        serial.sock.sendall(b":wq\r")
        got = clean(serial.output_to_prompt(timeout=60))
        rows = m.screen()
        check("VGA: Mbl clears the screen as it quits",
              rows[0][0].rstrip() == "russia>" and rows[1][0].strip() == "", repr(rows[:2]))
        serial.command("print(_): st")
        got = clean(serial.output_to_prompt())
        check("Mbl exits with 0", got == "0", repr(got))
        serial.command("halt(_):")
        try:
            code = m.proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            code = None
        check("halt(_): stops the machine", code == 1, "exit status %r" % code)
    except (TimeoutError, EOFError) as e:
        check("Mbl conversation", False, str(e))
    finally:
        m.close()

    # the next boot: the note is on the disk
    m = Machine(qemu, [(disk, "raw")], port + 2, log, monitor=port + 3)
    serial = m.serial
    try:
        serial.output_to_prompt(timeout=60)
        serial.command('cat(_): "/home/diary.txt"')
        got = clean(serial.output_to_prompt())
        check("after the reboot the note is there", got == "\n".join(NOTE), repr(got))
        serial.command('run(st): "/src/ussr/src/Mbl/Mbl.su" "/home/diary.txt"')
        status = mbl_frame(serial)
        rows = m.screen()
        check("Mbl opens the note", status.startswith(" NORMAL  /home/diary.txt    ")
              and rows[0][0].rstrip() == NOTE[0], repr([status, rows[0][0]]))
        serial.sock.sendall(b":q\r")
        serial.output_to_prompt(timeout=60)
        # the shell's own struct types live on under the ones the
        # editor's russia declared and gave back
        serial.command('print(_): "the shell is well"')
        got = clean(serial.output_to_prompt())
        check("the shell is well after the editor", got == "the shell is well", repr(got))
        serial.command("fsck(_):")
        got = clean(serial.output_to_prompt())
        check("the disk checks clean after it",
              re.fullmatch(r"\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to \d+", got)
              is not None, repr(got))
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("Mbl after the reboot", False, str(e))
    finally:
        m.close()


def mbl_uefi(qemu, work, port, log, check, desktop=True):
    firmware = find_ovmf(qemu)
    if firmware is None or not os.path.isfile(ISO):
        print("SKIP Mbl UEFI test needs OVMF and ussr.iso")
        return
    extra = uefi_drives(firmware, os.path.join(work, "mbl_uefi_vars.fd")) + [
        "-machine", "q35,i8042=off",
        "-device", "qemu-xhci,id=xhci",
        "-device", "usb-kbd,bus=xhci.0",
    ]
    m = Machine(qemu, [], port, log, monitor=port + 1, cdrom=ISO, extra=extra)
    try:
        boot = clean(m.serial.output_to_prompt(timeout=60))
        check("UEFI Mbl test has a USB keyboard and a RAM root",
              "xHCI USB keyboard ready" in boot and "root:    /dev/ram" in boot, boot)
        m.keys('run(st): "Mbl" "/home/usb-note.txt"\n', hold_ms=50)
        status = mbl_frame(m.serial)
        check("UEFI Mbl opens from the USB keyboard", "NORMAL  /home/usb-note.txt" in status, status)
        m.keys("iusb draft", hold_ms=50)
        m.monitor_command("sendkey esc 50")
        time.sleep(0.15)
        m.keys("h", hold_ms=50)
        m.serial.read_until(b"NORMAL  /home/usb-note.txt [+]", timeout=60)
        m.serial.sock.sendall(b"0/draft\r")
        m.serial.read_until(b"1:5 100%", timeout=60)
        check("UEFI Mbl search moves to the match", True)
        m.serial.sock.sendall(b"/[\r")
        m.serial.read_until(b"bad pattern", timeout=60)
        check("UEFI Mbl rejects an invalid pattern without exiting", True)
        m.serial.sock.sendall(b":s/draft/saved/\r")
        m.serial.read_until(b"usb saved", timeout=60)
        m.keys(":wq\n", hold_ms=50)
        m.serial.output_to_prompt(timeout=60)
        m.serial.command('cat(_): "/home/usb-note.txt"')
        got = clean(m.serial.output_to_prompt())
        check("UEFI Mbl saves edits and substitutions from the console", got == "usb saved", repr(got))
        if desktop and "gui:     Petersburg" in boot:
            mbl_in_terminal(m, work, check)
    except (TimeoutError, EOFError) as e:
        check("UEFI Mbl conversation", False, str(e))
    finally:
        m.close()


def mbl_in_terminal(m, work, check):
    m.keys('kremlin():\n', hold_ms=50)
    deadline = time.monotonic() + 180
    while not kremlin_panel(m.pixels(work)):
        if time.monotonic() >= deadline:
            raise TimeoutError("Kremlin did not render for the terminal test")
        time.sleep(1)
    for key in ("tab", "tab", "ret"):
        m.monitor_command("sendkey " + key + " 80")
        time.sleep(0.5)
    m.serial.output_to_prompt(timeout=180)
    m.keys('run(st): "Mbl" "/home/window-note.txt"\n', hold_ms=50)
    status = mbl_frame(m.serial)
    check("Mbl opens inside Kremlin's Mbltishi terminal",
          "NORMAL  /home/window-note.txt" in status, status)
    m.keys("iwindow note", hold_ms=50)
    m.monitor_command("sendkey esc 50")
    time.sleep(0.15)
    m.keys(":wq\n", hold_ms=50)
    m.serial.output_to_prompt(timeout=60)
    m.keys('cat(_): "/home/window-note.txt"\n', hold_ms=50)
    got = clean(m.serial.read_until(b"\r\nwindow note\r\n", timeout=60))
    check("Mbl saves in Mbltishi and returns to its shell", got.endswith("window note"), got)


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def http(url, data=None, headers=None, timeout=120):
    """(status, headers, body) of a request, redirects not followed."""
    opener = urllib.request.build_opener(NoRedirect)
    req = urllib.request.Request(url, data=data, headers=headers or {})
    try:
        with opener.open(req, timeout=timeout) as r:
            return r.status, r.headers, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.headers, e.read()


POST_TEXT = "Served by **Moscow**: Ukraine over the kernel's own TCP/IP."


def firewall(qemu, disk, port, log, check):
    """A server on a port no rule opens: Ukraine listens, and a client
    of this machine gets nothing, Murmansk dropping its SYN."""
    web = port + 4
    m = Machine(qemu, [(disk, "raw")], port, log, forward=[(web, 18992)])
    serial = m.serial
    try:
        serial.output_to_prompt(timeout=60)
        serial.command('run(st): "/src/ussr/tests/ukraine_http.su"')
        said = clean(serial.read_until(b"ukraine: listening on", timeout=600))
        check("Ukraine listens on 18992", "ukraine: listening on" in said, said)
        try:
            status, headers, body = http("http://127.0.0.1:%d/health" % web, timeout=15)
            got = "HTTP %r %r" % (status, body[:60])
        except OSError as e:
            got = None
        check("Murmansk keeps a port no rule opens shut", got is None, repr(got))
    except (TimeoutError, EOFError) as e:
        check("firewall conversation", False, str(e))
    finally:
        m.close()


NOVGOROD = ('run(st): "novgorod" "--http" "--host" "0.0.0.0" "--port" "8080" '
            '"--data" "/home/novgorod" "--static" "/src/ussr/src/novgorod/static" '
            '"--kvdb" "/home/novgorod/posts.kv"')


def novgorod(qemu, disk, port, log, check):
    """Starts Novgorod in Moscow, its posts in a Dubna KV store, with host
    port port + 4 forwarded to its 8080; reads and posts over HTTP, then
    boots again and reads the post back from the store."""
    web = port + 4
    base = "http://127.0.0.1:%d" % web
    m = Machine(qemu, [(disk, "raw")], port, log, forward=[(web, 8080)])
    serial = m.serial
    try:
        serial.output_to_prompt(timeout=60)
        serial.command(NOVGOROD)
        t0 = time.time()
        said = clean(serial.read_until(b"ukraine: listening on 0.0.0.0", timeout=1200))
        check("Novgorod starts from its source and listens (%.0f s)" % (time.time() - t0),
              "novgorod: 0 posts in /home/novgorod" in said, said)
        status, headers, body = http(base + "/")
        page = body.decode("utf-8", "replace")
        check("GET / over Moscow's TCP", status == 200
              and '<a href="/c/">/c/ C and systems</a>' in page, "%r %r" % (status, page[:300]))
        status, headers, body = http(base + "/static/novgorod.css")
        with open(os.path.join(ROOT, "src", "novgorod", "static", "novgorod.css"), "rb") as f:
            css = f.read()
        check("GET /static/novgorod.css, %d bytes in segments" % len(css),
              status == 200 and body == css, "%r %d bytes" % (status, len(body)))
        boundary = "----moscowtest"
        fields = [("board", "c"), ("thread", "0"), ("subject", "Moscow"),
                  ("text", POST_TEXT), ("website", ""), ("mime", ""),
                  ("imgw", ""), ("imgh", ""), ("img", "")]
        form = "".join('--%s\r\nContent-Disposition: form-data; name="%s"\r\n\r\n%s\r\n'
                       % (boundary, k, v) for k, v in fields) + "--%s--\r\n" % boundary
        status, headers, body = http(base + "/post", form.encode(),
                                     {"Content-Type": "multipart/form-data; boundary=" + boundary})
        check("POST /post makes thread 1", status == 303
              and headers.get("Location") == "/c/res/1#p1", "%r %r %r" % (status, dict(headers), body[:300]))
        status, headers, body = http(base + "/c/res/1")
        page = body.decode("utf-8", "replace")
        check("the thread shows the post", status == 200 and "Moscow" in page
              and "Served by <b>Moscow</b>" in page, "%r %r" % (status, page[-1500:]))
        status, headers, body = http(base + "/nothing/here/at/all")
        check("an unknown page is 404", status == 404, repr(status))
    except (TimeoutError, EOFError, OSError) as e:
        check("Novgorod over the network", False, str(e))
    finally:
        # the server runs until it is stopped: the machine is turned off
        m.close()

    m = Machine(qemu, [(disk, "raw")], port + 2, log, forward=[(web, 8080)])
    serial = m.serial
    try:
        serial.output_to_prompt(timeout=60)
        serial.command("fsck(_):")
        got = clean(serial.output_to_prompt())
        check("the disk checks clean after it",
              re.fullmatch(r"\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to \d+", got)
              is not None, repr(got))
        serial.command('ls(_): "/home/novgorod/posts"')
        got = clean(serial.output_to_prompt())
        check("no post files: the post is in the store", got == "", repr(got))
        serial.command('bsize(n): "/home/novgorod/posts.kv"')
        serial.output_to_prompt()
        serial.command("print(_): {n % 4096 = 0 && n >= 4 * 4096}")
        got = clean(serial.output_to_prompt())
        check("the store is whole pages: metas, a leaf, the free list, the value", got == "true", repr(got))
        serial.command(NOVGOROD)
        said = clean(serial.read_until(b"ukraine: listening on 0.0.0.0", timeout=1200))
        check("after the reboot Novgorod finds the post in the store",
              "novgorod: 1 posts in /home/novgorod" in said, said)
        status, headers, body = http(base + "/c/res/1")
        page = body.decode("utf-8", "replace")
        check("the thread is served again", status == 200
              and "Served by <b>Moscow</b>" in page, "%r %r" % (status, page[-1500:]))
    except (TimeoutError, EOFError, OSError) as e:
        check("Novgorod's post after the reboot", False, str(e))
    finally:
        m.close()


CERT = os.path.join(ROOT, "tests", "ryazan", "localhost.cert.pem")
KEY = os.path.join(ROOT, "tests", "ryazan", "localhost.key.pem")


class FakeModel(BaseHTTPRequestHandler):
    """An OpenAI-compatible model for Lenin in Moscow, over HTTPS: "slim"
    answers what the test wants, "wrong" does not; refining gets a prompt."""
    calls = []

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        system = next((m["content"] for m in body["messages"] if m["role"] == "system"), "")
        FakeModel.calls.append(body["model"])
        if "precise prompt" in system:
            text = "Write a file that holds the word good and nothing else."
        elif body["model"] == "slim":
            text = "```\ngood\n```\n"
        else:
            text = "Here:\n```\nbad\n```\n"
        out = json.dumps({"id": "m", "object": "chat.completion", "choices": [
            {"index": 0, "message": {"role": "assistant", "content": text},
             "finish_reason": "stop"}]}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(out)))
        self.end_headers()
        self.wfile.write(out)

    def log_message(self, *args):
        pass


def ussr_text(text):
    """text as a USSR string literal for the serial console"""
    return '"%s"' % text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")


class Hello(BaseHTTPRequestHandler):
    def do_GET(self):
        body = b"hello from the host"
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def shell_kib(text):
    m = re.search(r"^ +0  run +\d+ +(\d+)  moscow$", text, re.M)
    return int(m.group(1)) if m else 0


def kv_kib(say):
    """KiB of the kernel's value heap mapped so far: its pages stay"""
    say("k_gc(kvg):")
    say("at(kvm): kvg 2")
    got = say("print(_): {kvm / 1024}")
    m = re.search(r"([\d.]+)\s*$", got)
    return float(m.group(1)) if m else 0


def free_kib(text):
    m = re.search(r"free (\d+) KiB", text)
    return int(m.group(1)) if m else -1


def tasks(qemu, disk, port, log, check):
    """Tasks: a program that never waits is switched out by the timer, so
    the shell answers; a program next to the shell runs, ends and gives
    its status and its memory back; kill ends one; Novgorod serves from a
    task of its own while the shell uses the same network; the kernel's
    collector keeps its heap small. fg gives a task the console (Ctrl-Z,
    Ctrl-C); limit ends a task over it; prio gives more CPU."""
    web = port + 4
    base = "http://127.0.0.1:%d" % web
    m = Machine(qemu, [(disk, "raw")], port, log, forward=[(web, 8080)])
    serial = m.serial

    def say(line, timeout=120):
        serial.command(line)
        return clean(serial.output_to_prompt(timeout=timeout))

    try:
        serial.output_to_prompt(timeout=60)
        got = say("tasks(_):")
        check("tasks(_): the kernel's task", re.search(r"^ +0  run +\d+ +\d+  moscow$", got, re.M)
              is not None, got)
        before = free_kib(say("mem(_):"))
        shell_before = shell_kib(say("tasks(_):"))
        kv_before = kv_kib(say)
        got = say('spawn(b): "/src/ussr/tests/moscow_busy.su"')
        check("spawn starts a task", got == "[1] /src/ussr/tests/moscow_busy.su", got)
        time.sleep(5)
        t0 = time.time()
        got = say('print(_): "the shell answers"', timeout=60)
        check("the shell answers next to a task that never waits (%.1f s)" % (time.time() - t0),
              got == "the shell answers", got)
        got = say("tasks(_):")
        busy = re.search(r"^ +1  run +(\d+) +(\d+)  /src/ussr/tests/moscow_busy\.su$", got, re.M)
        check("the busy task has had the CPU, in an address space of its own",
              busy is not None and int(busy.group(1)) > 500 and int(busy.group(2)) > 0, got)
        got = say('spawn(t): "/src/ussr/tests/moscow_tick.su"')
        check("a second task", got == "[2] /src/ussr/tests/moscow_tick.su", got)
        got = say("wait(st): t", timeout=300)
        got += "\n" + say("print(_): st")
        check("the ticking task runs, reads the end of its input, ends with its status",
              got.count("tick") == 6 and "\n-1\n" in "\n" + got and got.endswith("\n7"), got)
        got = say("kill(r): b")
        got += "\n" + say("wait(st): b") + "\n" + say("print(_): st")
        check("kill ends the busy task: status 137", got.endswith("137"), got)
        got = say("tasks(_):")
        check("only the kernel's task is left", got.count("\n") == 1, got)
        after = free_kib(say("mem(_):"))
        shell_after = shell_kib(say("tasks(_):"))
        kv_after = kv_kib(say)
        # what the shell itself took meanwhile (its REPL lines) and the
        # pages the kernel's value heap mapped (they stay its) aside
        lost = before - after - (shell_after - shell_before) - (kv_after - kv_before)
        check("the tasks' memory is given back (%d KiB unaccounted)" % lost,
              before > 0 and abs(lost) < 4096,
              "free %d -> %d, the shell %d -> %d, kernel values %d -> %d KiB"
              % (before, after, shell_before, shell_after, kv_before, kv_after))
        got = say("kill(r): 0")
        check("task 0 is not to be killed", "kill: no task 0 to end" in got, got)
        # the console to a task: fg; Ctrl-Z gives it back, Ctrl-C ends it
        say('spawn(e): "/src/ussr/tests/moscow_echo.su"')
        serial.command("fg(st): e")
        time.sleep(2)
        serial.sock.sendall(b"hello\r")
        got = clean(serial.read_until(b"echo: hello", timeout=60))
        check("fg: the task reads the console", got.endswith("echo: hello"), got)
        serial.sock.sendall(b"bye\r")
        serial.output_to_prompt(timeout=60)
        got = say("print(_): st")
        check("and fg gives its status when it ends", got == "3", got)
        say('spawn(e): "/src/ussr/tests/moscow_echo.su"')
        serial.command("fg(st): e")
        time.sleep(2)
        serial.sock.sendall(bytes([26]))
        got = clean(serial.output_to_prompt(timeout=60))
        got += "\n" + say("print(_): st")
        check("Ctrl-Z gives the console back, the task goes on in the background",
              "^Z" in got and "goes on in the background" in got and "-2" in got.split("\n"), got)
        got = say("wait(st): e", timeout=60) + "\n" + say("print(_): st")
        check("in the background it reads the end of its input",
              got.endswith("5"), got)
        say('spawn(b): "/src/ussr/tests/moscow_busy.su"')
        serial.command("fg(st): b")
        time.sleep(2)
        serial.sock.sendall(bytes([3]))
        got = clean(serial.output_to_prompt(timeout=60))
        got += "\n" + say("print(_): st")
        check("Ctrl-C ends the console's task, even one that never reads: 130",
              "^C" in got and got.endswith("130"), got)
        # a memory limit
        say('spawn(g): "/src/ussr/tests/moscow_grow.su"')
        # it may go over the limit before wait comes: what limit printed counts
        got = say("limit(_): g 16384")
        got += "\n" + say("wait(st): g", timeout=120) + "\n" + say("print(_): st")
        check("a task over its memory limit ends: status 1",
              "went over its memory limit" in got and got.endswith("\n1"), got)
        # priorities: a slice of 4 ticks against 1
        say('spawn(b1): "/src/ussr/tests/moscow_busy.su"')
        say('spawn(b2): "/src/ussr/tests/moscow_busy.su"')
        say("prio(_): b2 4")

        def cpu(text, name):
            m = re.search(r"^ +%s  run +(\d+) " % name, text, re.M)
            return int(m.group(1)) if m else 0
        got0 = say("tasks(_):")
        ids = re.findall(r"^ +(\d+)  run .*moscow_busy\.su$", got0, re.M)
        time.sleep(8)
        got1 = say("tasks(_):")
        say("kill(_): b1")
        say("kill(_): b2")
        if len(ids) == 2:
            d1 = cpu(got1, ids[0]) - cpu(got0, ids[0])
            d2 = cpu(got1, ids[1]) - cpu(got0, ids[1])
        else:
            d1 = d2 = 0
        check("prio 4 gets about 4 times the CPU of prio 1 (%d ms, %d ms)" % (d2, d1),
              d1 > 0 and 2.5 < d2 / d1 < 6, got0 + "\n" + got1)
        # Novgorod in a task: the network is its own
        serial.command(NOVGOROD.replace("run(st):", "spawn(nv):"))
        said = clean(serial.read_until(b"ukraine: listening on 0.0.0.0", timeout=1200))
        check("Novgorod listens from a task of its own",
              re.search(r"novgorod: \d+ posts", said) is not None, said)
        status, headers, body = http(base + "/")
        check("GET / from Novgorod's task", status == 200, repr(status))
        got = say('ping(n): "10.0.2.2" 1')
        check("the shell pings while Novgorod serves: one network stack for both",
              "reply from 10.0.2.2: seq 1" in got, got)
        status, headers, body = http(base + "/")
        check("and Novgorod still answers", status == 200, repr(status))
        say("kill(r): nv")
        try:
            status, headers, body = http(base + "/", timeout=10)
            gone = False
        except OSError:
            gone = True
        check("killed, its socket goes with it", gone, "still answered %r" % (status,))
        serial.command('spawn(nv): "novgorod" "--http" "--host" "0.0.0.0" "--port" "8080" '
                       '"--data" "/home/novgorod" "--static" "/src/ussr/src/novgorod/static" '
                       '"--kvdb" "/home/novgorod/posts.kv"')
        serial.read_until(b"listening", timeout=240)
        status, headers, body = http(base + "/")
        check("and its port is free: a new Novgorod listens on it", status == 200, repr(status))
        say("kill(r): nv")
        got = say('ping(n): "10.0.2.2" 1', timeout=60)
        check("the network goes on", "reply from 10.0.2.2: seq 1" in got, got)
        # the kernel's collector: kernel calls that leave garbage
        got = say('run(_): "/src/ussr/tests/moscow_garbage.su"', timeout=900)
        runs = re.search(r"garbage: collections\n(\d+)", got)
        used = re.search(r"garbage: kernel values in use, KiB\n([\d.]+)", got)
        check("the kernel's collector keeps its heap small (%s collections, %s KiB in use)"
              % (runs and runs.group(1), used and used.group(1)),
              runs is not None and int(runs.group(1)) > 0 and used is not None
              and float(used.group(1)) < 65536, got)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError, OSError) as e:
        check("tasks conversation", False, str(e))
    finally:
        m.close()


def native(qemu, disk, port, log, check):
    """Linux programs: a static PIE ELF program runs in ring 3 and the kernel
    answers its system calls. The test program goes through memory, time and
    files; a bad pointer ends only it; the timer takes the CPU from one that
    never waits; limit and Ctrl-C reach it. Then ussr itself, the same C as on
    a host: a script, -c for a .ru that Moscow's VM runs, its REPL."""
    m = Machine(qemu, [(disk, "raw")], port, log)
    serial = m.serial

    def say(line, timeout=120):
        serial.command(line)
        return clean(serial.output_to_prompt(timeout=timeout))

    try:
        serial.output_to_prompt(timeout=60)
        say('file_exists(f): "/bin/ussr"')
        has_ussr = say("print(_): f") == "true"
        # which runtime a program gets: a .su is compiled by /bin/ussr for
        # the NASM runtime (2), and goes through russia.ru (3) without it
        say('runtime(rt): "/src/ussr/tests/regex_test.su"')
        got = say("print(_): rt")
        check("a .su runs on runtime %d" % (2 if has_ussr else 3),
              got == ("2" if has_ussr else "3"), got)
        say('runtime(rt): "russia"')
        got = say("print(_): rt")
        check("a .ru runs on the NASM runtime, 2", got == "2", got)
        say('runtime(rt): "/home/no-such-program.su"')
        got = say("print(_): rt")
        check("a program that is not there has none, 0", got == "0", got)
        if not has_ussr:
            print("SKIP no /bin/ussr: built on a Linux host (moscow.mk)")
            return
        before = free_kib(say("mem(_):"))
        shell_before = shell_kib(say("tasks(_):"))
        kv_before = kv_kib(say)
        got = say('run(st): "/bin/moscow_native" "x"')
        check("a Linux program runs: arguments, environment, malloc, mmap, SSE",
              "native: 2 args, argv0 /bin/moscow_native, HOME=/home" in got
              and "native: malloc 7" in got and "native: mmap 9" in got
              and "native: real 20" in got and "native: clock ok" in got, got)
        check("its files: write, read back, stat, a directory, an error",
              "native: read back: written by a Linux program" in got
              and "native: stat size 27, dir 0" in got and "native: /etc has motd: 1" in got
              and "native: binary 8 0 200 122" in got and "native: pread 200" in got
              and "native: open of nothing: errno 2" in got
              and "native: cwd /home/nd" in got, got)
        got = say("print(_): st")
        check("its exit status", got == "11", got)
        got = say('cat(_): "/home/native.txt"')
        check("what it wrote is on the disk for the kernel",
              "written by a Linux program" in got, got)
        after = free_kib(say("mem(_):"))
        shell_after = shell_kib(say("tasks(_):"))
        kv_after = kv_kib(say)
        lost = before - after - (shell_after - shell_before) - (kv_after - kv_before)
        check("its memory comes back (%d KiB unaccounted)" % lost, abs(lost) < 4096,
              "free %d -> %d, the shell %d -> %d, kernel values %d -> %d KiB"
              % (before, after, shell_before, shell_after, kv_before, kv_after))
        serial.command('run(st): "/bin/moscow_native" "read"')
        serial.read_until(b"native: cwd", timeout=120)
        time.sleep(2)
        serial.sock.sendall(b"typed here\r")
        got = clean(serial.output_to_prompt(timeout=120))
        check("it reads the console", "native: stdin: typed here" in got, got)
        got = say('run(st): "/bin/moscow_native" "bad"')
        got += "\n" + say("print(_): st")
        check("a bad pointer ends only it: status 139",
              "the program stopped: exception 14" in got and got.endswith("139"), got)
        say('spawn(b): "/bin/moscow_native" "busy"')
        time.sleep(4)
        got = say('print(_): "the shell answers"', timeout=60)
        # (what the program printed before its loop may come in between)
        check("the timer takes the CPU from a program in ring 3",
              got.endswith("the shell answers"), got)
        serial.command("fg(st): b")
        time.sleep(2)
        serial.sock.sendall(bytes([3]))
        got = clean(serial.output_to_prompt(timeout=60))
        got += "\n" + say("print(_): st")
        check("Ctrl-C ends it: 130", "^C" in got and got.endswith("130"), got)
        say('spawn(g): "/bin/moscow_native" "grow"')
        # it may go over the limit before wait comes: what limit printed counts
        got = say("limit(_): g 16384")
        got += "\n" + say("wait(st): g", timeout=120) + "\n" + say("print(_): st")
        check("over its memory limit it ends: status 1",
              "went over its memory limit" in got and got.endswith("\n1"), got)
        say('writefile(_): "/home/h.su" "print(_): \\"ussr on Moscow\\"\\nset(s): 0\\n'
            'set(i): 0\\nwhile(_): {i < 1000} [\\n set(s): {s + i}\\n set(i): {i + 1}\\n]\\n'
            'print(_): s\\n"')
        got = say('run(st): "ussr" "/home/h.su"') + "\n" + say("print(_): st")
        check("ussr runs a script", got == "ussr on Moscow\n499500\n0", got)
        say('run(st): "ussr" "-c" "/home/h.su" "/home/h.ru"')
        got = say('run(st): "/home/h.ru"')
        check("ussr -c writes a program Moscow's VM runs",
              got == "ussr on Moscow\n499500", got)
        say('runtime(rt): "ussr"')
        got = say("print(_): rt")
        check("ussr itself is runtime 1", got == "1", got)
        # run(_) of a .su from the russia shell: /bin/ussr -c compiles it and
        # the NASM runtime runs it
        got = say('run(st): "/home/h.su"') + "\n" + say("print(_): st")
        check("a .su from the shell: compiled, run on the NASM runtime",
              got == "ussr on Moscow\n499500\n0", got)
        got = say('ls(_): "/tmp"')
        check("the compiled .ru is not left behind", "moscow-" not in got, got)
        say('writefile(_): "/home/args.su" "init(r): n v [\\n set(r): 3\\n'
            ' at(a): v 0\\n print(_): n\\n print(_): a\\n]\\n"')
        got = say('run(st): "/home/args.su" "first" "second"') + "\n" + say("print(_): st")
        check("its arguments, and its status", got == "2\nfirst\n3", got)
        # async is russia.ru's, not the NASM runtime's: such a program goes
        # to russia (3), the check after compiling runs nothing of it
        say('writefile(_): "/home/later.su" "job(r): x [\\n set(r): 0\\n print(_): x\\n]\\n'
            'async(p): \\"job\\" \\"from a job\\"\\nawait(st): p\\nprint(_): \\"after it\\"\\n"')
        say('runtime(rt): "/home/later.su"')
        got = say("print(_): rt")
        check("a .su calling what the NASM runtime lacks goes to russia, 3", got == "3", got)
        got = say('run(st): "/home/later.su"', timeout=300) + "\n" + say("print(_): st")
        check("and runs there, once", got == "from a job\nafter it\n0", got)
        say('writefile(_): "/home/bad.su" "print(_): {1 +\\n"')
        got = say('run(st): "/home/bad.su"') + "\n" + say("print(_): st")
        check("a .su that does not compile: ussr says why, once, and run fails",
              not got.endswith("\n0") and got.count("bad.su") == 1, got)
        serial.command('run(st): "ussr"')
        serial.read_until(b"ussr> ", timeout=120)
        serial.sock.sendall(b'print(_): "in the repl"\r')
        got = clean(serial.read_until(b"ussr> ", timeout=60))
        check("ussr's REPL", "in the repl" in got, got)
        serial.sock.sendall(bytes([4]))
        serial.output_to_prompt(timeout=60)
        got = say("print(_): st")
        check("and Ctrl-D ends it", got == "0", got)
        # starting programs: posix_spawn and execve, as musl does them
        got = say('run(st): "/bin/moscow_native" "spawn"', timeout=300) + "\n" + say("print(_): st")
        check("posix_spawn: the child runs, its output to a file, waitpid gives its status",
              "spawn: pid given, status 9" in got and "spawn: it wrote child: hello" in got, got)
        check("a program that is not there: posix_spawn says so, the parent goes on",
              "spawn: /bin/no_such_program: No such file or directory" in got
              and "spawn: the parent goes on" in got and got.endswith("\n0"), got)
        got = say('run(st): "/bin/moscow_native" "exec"', timeout=300) + "\n" + say("print(_): st")
        check("execv: the program becomes the other one, its status is the run's",
              got == "child: from exec\n9", got)
        say('writefile(_): "/home/ext.su" %s' % ussr_text(
            'moscow_native(s): "child" "via ussr"\nprint(_): s\n'
            'setenv(_): "USSR_EXTERNAL_OUTPUT" "/home/ext.out"\n'
            'moscow_native(s): "child" "to a file"\nunsetenv(_): "USSR_EXTERNAL_OUTPUT"\n'
            'readfile(t): "/home/ext.out"\nprint(_): t\n'
            'tls_backend(b):\nprint(_): b\n'))
        got = say('run(st): "ussr" "/home/ext.su"', timeout=300)
        check("ussr runs a program of PATH: posix_spawn in Moscow",
              got.startswith("child: via ussr\n9\n"), got)
        check("USSR_EXTERNAL_OUTPUT: its output to a file, no shell needed",
              "\nchild: to a file\n" in got, got)
        check("ussr has TLS in Moscow: OpenSSL", got.endswith("\nopenssl"), got)
        # Lenin in Moscow: its models over HTTPS, its tests with no shell
        server = HTTPServer(("127.0.0.1", 0), FakeModel)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(CERT, KEY)
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        url = "https://localhost:%d/v1/chat/completions" % server.server_address[1]
        try:
            # the certificate is for localhost: here that is the host
            say('writefile(_): "/etc/hosts" "10.0.2.2 localhost\\n"')
            say('writefile(_): "/home/models.conf" %s' % ussr_text(
                "openai slim - %s\nopenai wrong - %s\n" % (url, url)))
            say('writefile(_): "/home/lt.su" %s' % ussr_text(
                'init(r): n v [\n set(r): 1\n at(f): v 0\n readfile(t): f\n chr(nl): 10\n'
                ' concat(want): "good" nl\n if(_): {t = want} [ set(r): 0 ]\n'
                ' else(_): [\n  concat(m): "not good: " t\n  print(_): m\n ]\n]\n'))
            say('writefile(_): "/home/lenin_go.su" %s' % ussr_text(
                '$include "/src/ussr/src/lenin/lenin.su"\n'
                'init(r): n v [\n'
                ' setenv(_): "RYAZAN_CA_FILE" "/src/ussr/tests/ryazan/localhost.cert.pem"\n'
                ' lenin_main(r): v\n]\n'))
            got = say('run(st): "ussr" "/home/lenin_go.su" "--models" "/home/models.conf" '
                      '"--dir" "/home/lenin-out" "--cycles" "1" "--no-history" '
                      '"--test" "ussr /home/lt.su" "--ext" ".txt" "say good"', timeout=900)
            got += "\n" + say("print(_): st")
            check("Lenin in Moscow asks its models over HTTPS",
                  FakeModel.calls.count("slim") >= 2 and "wrong" in FakeModel.calls,
                  "calls %r\n%s" % (FakeModel.calls, got))
            check("with no shell it runs the tests as programs",
                  "no shell: a test runs as a program" in got, got)
            check("and picks the answer that passes",
                  "| 1 | slim | passed |" in got and "| 1 | wrong | FAILED |" in got
                  and "Best: cycle 1, slim." in got and got.endswith("\n0"), got)
            got = say('readfile(t): "/home/lenin-out/cycle1_wrong.log"') + say("print(_): t")
            check("the failed test's output is kept for the next model", "not good: bad" in got, got)
        finally:
            say('remove_file(_): "/etc/hosts"')
            server.shutdown()
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError, OSError) as e:
        check("Linux programs conversation", False, str(e))
    finally:
        m.close()


class Repository(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def host_belarus(*args):
    """belarus.su on this machine, through the ussr that built the disk."""
    ussr = os.path.join(ROOT, "ussr.exe" if os.name == "nt" else "ussr")
    env = dict(os.environ, USSR_KIEV="", USSR_MOSCOW="")
    subprocess.run([ussr, os.path.join("src", "belarus", "belarus.su")] + list(args),
                   cwd=ROOT, env=env, check=True, stdout=subprocess.DEVNULL)


def ural(qemu, disk, port, log, check):
    """Ural, the package manager, as on a host: the same C, with SQLite, curl
    and OpenSSL in it. On Moscow it packs a repository; this machine serves
    those files over HTTPS (QEMU shows it as 10.0.2.2, /etc/hosts calls it
    ural.test); after a reboot Ural refuses the server while its certificate
    is not trusted, then installs from it, and uninstalls. On a copy of the
    disk: the other phases do not see its /etc/hosts or its test certificate."""
    work = tempfile.mkdtemp(prefix="moscow_ural_")
    copy = os.path.join(work, "ural.img")
    shutil.copyfile(disk, copy)
    site = os.path.join(work, "site", "repo")
    os.makedirs(site)
    handler = functools.partial(Repository, directory=os.path.join(work, "site"))
    server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(os.path.join(ROOT, "tests", "ural", "ural.test.cert.pem"),
                        os.path.join(ROOT, "tests", "ural", "ural.test.key.pem"))
    server.socket = ctx.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = "https://ural.test:%d/repo" % server.server_address[1]

    m = Machine(qemu, [(copy, "raw")], port, log)
    serial = m.serial

    def say(line, timeout=300):
        serial.command(line)
        return clean(serial.output_to_prompt(timeout=timeout))

    try:
        serial.output_to_prompt(timeout=60)
        say('file_exists(f): "/bin/ural"')
        if say("print(_): f") != "true":
            print("SKIP no /bin/ural: built on a Linux host (moscow.mk)")
            return
        got = say('run(st): "ural" "init"') + "\n" + say("print(_): st")
        check("ural starts and makes its SQLite database", got.endswith("0"), got)
        say('writefile(_): "/home/repo/hello/box.uno" "\'Package{name=`hello`,version=`1.0.0`,'
            'description=`a test`,entry=`hello.su`,dependencies=[],files=[],'
            'license=`MIT`,minimum_ussr=`0.1.0`,source=``}\'"')
        say('writefile(_): "/home/repo/hello/hello.su" "print(_): \\"hello from a package\\"\\n"')
        got = say('run(st): "ural" "pack" "/home/repo" "%s"' % url)
        got += "\n" + say("print(_): st")
        check("ural pack makes a repository: ZIP, manifest, SQLite index", got.endswith("0"), got)
        got = say('ls(_): "/home/repo"')
        check("the repository's files are on the disk",
              "hello-1.0.0.ural" in got and "hello-box.uno" in got and "ussr.boxes" in got, got)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
        m.proc.wait(timeout=20)
        m.close()
        for name in re.findall(r"^- +\d+  (\S+)$", got, re.M):
            host_belarus("get", copy, "/home/repo/" + name, os.path.join(site, name))

        m = Machine(qemu, [(copy, "raw")], port, log)
        serial = m.serial
        serial.output_to_prompt(timeout=60)
        say('writefile(_): "/etc/hosts" "10.0.2.2 ural.test\\n"')
        got = say('run(st): "ural" "server" "add" "%s"' % url)
        got += "\n" + say("print(_): st")
        check("ural server add", got.endswith("0"), got)
        got = say('run(st): "ural" "install" "hello"') + "\n" + say("print(_): st")
        check("a certificate it does not trust stops ural", not got.endswith("\n0"), got)
        say('readfile(a): "/etc/ssl/certs.pem"')
        say('readfile(b): "/src/ussr/tests/ural/ural.test.cert.pem"')
        say("concat(c): a b")
        say('writefile(_): "/etc/ssl/certs.pem" c')
        got = say('run(st): "ural" "search" "hello"')
        check("ural search reads the index over HTTPS", "hello" in got, got)
        got = say('run(st): "ural" "install" "hello"') + "\n" + say("print(_): st")
        check("ural install: name lookup, HTTPS, hashes, ZIP, its records",
              got.endswith("\n0"), got)
        got = say('run(st): "ural" "list"')
        check("ural list has it", "hello" in got and "1.0.0" in got, got)
        got = say('run(st): "ussr" "/home/.ussr/packages/hello/hello.su"')
        check("what it installed runs", got == "hello from a package", got)
        got = say('run(st): "ural" "uninstall" "hello"') + "\n" + say("print(_): st")
        check("ural uninstall", got.endswith("0"), got)
        say('file_exists(f): "/home/.ussr/packages/hello/hello.su"')
        got = say("print(_): f")
        check("and the file is gone", got == "false", got)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError, OSError, subprocess.SubprocessError) as e:
        check("ural conversation", False, str(e))
    finally:
        m.close()
        server.shutdown()
        shutil.rmtree(work, ignore_errors=True)


def gui(qemu, disk, work, port, log, check):
    """Windows on the framebuffer: Kremlin, the desktop; Mbltishi, the
    terminal, started from its panel, with the shell in it; Klin, the
    calculator, and Alt+Tab; Tver, the file manager, over the Belarus
    root next to it; then text mode again. The mouse
    starts in the middle of the screen and QEMU moves it by pixels."""
    m = Machine(qemu, [(disk, "raw")], port, log, monitor=port + 1)
    serial = m.serial

    def wait_for(label, test, timeout=600):
        end = time.time() + timeout
        while True:
            shot = m.pixels(work)
            if test(shot):
                check(label, True)
                return True
            if time.time() > end:
                w, h, _ = shot
                check(label, False, "screen %dx%d" % (w, h))
                return False
            time.sleep(2)

    def dark(c):
        return max(c) < 12

    def click(dx, dy):
        # in steps: QEMU's PS/2 mouse carries a burst of packets only so
        # far, and a button sent meanwhile lands short of the target
        steps = max(1, (max(abs(dx), abs(dy)) + 99) // 100)
        for i in range(steps):
            m.monitor_command("mouse_move %d %d" % (dx * (i + 1) // steps - dx * i // steps,
                                                    dy * (i + 1) // steps - dy * i // steps))
            time.sleep(0.3)
        time.sleep(1.0)
        m.monitor_command("mouse_button 1")
        time.sleep(0.2)
        m.monitor_command("mouse_button 0")

    try:
        boot = clean(serial.output_to_prompt(timeout=60))
        check("the kernel loads Petersburg",
              "gui:     Petersburg from /lib/gui.so, 1024x768" in boot, boot)
        # typed on the keyboard, as a person starts it: the release of its
        # Enter is still in the PS/2 controller when the GUI takes it over
        m.keys('run(_): "kremlin"\n')
        # the panel's KREMLIN button, red, at the bottom left
        if not wait_for("Kremlin's desktop fills the 1024x768 screen",
                        lambda s: s[0] == 1024 and s[1] == 768 and pixel(s, 80, 745) == (179, 38, 30)):
            return
        # the Terminal pin: Mbltishi with the shell, whose console the
        # serial line has too
        click(-390, 369)
        said = clean(serial.read_until(b"Enter a command list or press Ctrl-D to exit.", timeout=600))
        check("Kremlin's Terminal starts Mbltishi with the USSR shell",
              "USSR Unified Shell Script REPL" in said, said)
        wait_for("Mbltishi's window is over the desktop",
                 lambda s: dark(pixel(s, 500, 330)) and not dark(pixel(s, 1000, 20)), 120)
        # the vmmouse: the pointer where the host's is, in and out of
        # QEMU's window
        mice = m.monitor_command("info mice")
        check("the GUI takes QEMU's absolute pointer, the vmmouse",
              re.search(r"\* Mouse #\d+: vmmouse \(absolute\)", mice) is not None, mice)
        # a click on the desktop takes the keys but leaves the window over
        # it; a click in the window gives them back
        click(578, -53)
        time.sleep(3)
        wait_for("a click on the desktop leaves Mbltishi over it",
                 lambda s: dark(pixel(s, 500, 330)), 60)
        click(-200, -370)
        time.sleep(2)
        m.keys('ls(_): "/bin"\n')
        # (stalin.ru: on every disk, the Linux programs or not)
        said = clean(serial.read_until(b"stalin.ru\r\n", timeout=120))
        check("a click in Mbltishi gives it the keys: ls lists /bin", "belarus.ru" in said, said)
        # back over the Terminal pin, where the Files pin's move starts
        for _ in range(6):
            m.monitor_command("mouse_move -63 70")
            time.sleep(0.3)
        m.monitor_command("mouse_move 0 3")
        time.sleep(1.0)
        m.keys('print(_): "hello world"\n')
        said = clean(serial.read_until(b"\r\nhello world\r\n", timeout=120))
        check("the shell in Mbltishi runs what is typed in its window", "hello world" in said, said)
        # Kremlin launched it as a task of its own, and goes on next to it
        m.keys("tasks(_):\n")
        said = clean(serial.read_until(b"Mbltishi.ru\r\n", timeout=120))
        check("Mbltishi is a task of its own next to Kremlin's",
              re.search(r"^ +0  (run|wait) .*moscow$", said, re.M) is not None
              and re.search(r"^ +\d+  run .*Mbltishi\.ru$", said, re.M) is not None, said)
        m.monitor_command("sendkey ctrl-d")
        wait_for("Mbltishi closes with the shell",
                 lambda s: pixel(s, 500, 330) != (0, 0, 0) and pixel(s, 80, 745) == (179, 38, 30), 300)
        # the Calculator pin: Klin, a Petersburg program with callbacks,
        # which russia.ru runs (on the NASM runtime its run(_): would only
        # return, and the window go with init)
        klin_casual = (219, 140, 41)
        focused_bar, idle_bar = (42, 79, 134), (58, 63, 74)
        click(156, 0)
        if wait_for("Kremlin's Calculator starts Klin",
                    lambda s: pixel(s, 400, 180) == klin_casual
                    and pixel(s, 500, 130) == focused_bar, 600):
            time.sleep(20)
            wait_for("Klin's window stays", lambda s: pixel(s, 400, 180) == klin_casual, 10)
            # Alt+Tab: the desktop, then Klin again
            m.monitor_command("sendkey alt-tab")
            wait_for("Alt+Tab gives the desktop the keys, Klin still over it",
                     lambda s: pixel(s, 500, 130) == idle_bar
                     and pixel(s, 400, 180) == klin_casual, 60)
            m.monitor_command("sendkey alt-tab")
            wait_for("Alt+Tab again brings Klin back",
                     lambda s: pixel(s, 500, 130) == focused_bar, 60)
        # the Files pin, Klin still asking for its events all the while:
        # Kremlin gets its click all the same. Tver on the root
        click(-78, 0)
        wait_for("Kremlin's Files starts Tver over the Belarus root, next to Klin",
                 lambda s: pixel(s, 300, 400) == (18, 20, 28) and pixel(s, 700, 400) == (18, 20, 28), 600)
        # its close box
        click(748, -680)
        wait_for("Tver closes with its window's box",
                 lambda s: pixel(s, 300, 400) != (18, 20, 28)
                 and pixel(s, 400, 180) == klin_casual, 300)
        # Klin's
        click(-269, 61)
        wait_for("Klin closes with its window's box",
                 lambda s: pixel(s, 400, 180) != klin_casual, 300)
        # Ctrl+Q, then Enter in the dialog: the shell, in text mode
        # (the prompts of the shell that ran in Mbltishi are not this one)
        serial.buf = b""
        m.monitor_command("sendkey ctrl-q")
        time.sleep(5)
        m.monitor_command("sendkey ret")
        serial.output_to_prompt(timeout=300)
        time.sleep(1)
        rows = m.screen()
        check("Kremlin exits to the shell, in text mode again",
              any(text.startswith("russia>") for text, _ in rows),
              "\n".join(text for text, _ in rows))
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("GUI conversation", False, str(e))
    finally:
        m.close()


def secure(qemu, disk, port, log, check):
    """TLS both ways: Moscow's client against an HTTPS server here (QEMU
    shows this machine as 10.0.2.2), and Novgorod over HTTPS."""
    server = HTTPServer(("127.0.0.1", 0), Hello)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(CERT, KEY)
    server.socket = ctx.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    host_port = server.server_address[1]
    web = port + 4
    base = "https://127.0.0.1:%d" % web
    client = ssl.create_default_context(cafile=CERT)
    m = Machine(qemu, [(disk, "raw")], port, log, forward=[(web, 8443)])
    serial = m.serial
    try:
        boot = clean(serial.output_to_prompt(timeout=60))
        check("the kernel loads BearSSL", "tls:     BearSSL from /lib/tls.so" in boot, boot)
        serial.command('file_exists(f): "/etc/ssl/certs.pem"')
        serial.output_to_prompt(timeout=60)
        serial.command("print(_): f")
        has_roots = clean(serial.output_to_prompt(timeout=60)) == "true"
        ca_arg = ' "/etc/ssl/certs.pem"' if has_roots else ""
        serial.command('run(st): "/src/ussr/tests/moscow_tls_client.su" "%d"%s' % (host_port, ca_arg))
        got = clean(serial.output_to_prompt(timeout=600))
        check("Moscow, a TLS client, checks the host's certificate",
              re.search(r"PASS handshake: TLS 1\.2, cipher suite 0x[0-9A-F]{4}", got) is not None, repr(got))
        check("and reads its page over TLS", "PASS response hello from the host" in got, repr(got))
        serial.command('run(st): "novgorod" "--host" "0.0.0.0" "--port" "8443" "--data" "/home/novgorod" '
                       '"--static" "/src/ussr/src/novgorod/static" "--kvdb" "/home/novgorod/posts.kv" '
                       '"--cert" "/src/ussr/tests/ryazan/localhost.cert.pem" '
                       '"--secret" "/src/ussr/tests/ryazan/localhost.key.pem"')
        said = clean(serial.read_until(b"ukraine: listening (HTTPS) on 0.0.0.0", timeout=1200))
        check("Novgorod listens over HTTPS", "listening (HTTPS)" in said, said)
        status, headers, body = https(base + "/", client)
        check("GET / over HTTPS, the certificate checked here", status == 200
              and '<a href="/c/">/c/ C and systems</a>' in body.decode("utf-8", "replace"), repr(status))
        boundary = "----moscowtls"
        fields = [("board", "prog"), ("thread", "0"), ("subject", "TLS"),
                  ("text", "Encrypted by **BearSSL** in Moscow."), ("website", ""),
                  ("mime", ""), ("imgw", ""), ("imgh", ""), ("img", "")]
        form = "".join('--%s\r\nContent-Disposition: form-data; name="%s"\r\n\r\n%s\r\n'
                       % (boundary, k, v) for k, v in fields) + "--%s--\r\n" % boundary
        status, headers, body = https(base + "/post", client, form.encode(),
                                      {"Content-Type": "multipart/form-data; boundary=" + boundary})
        location = headers.get("Location") if headers else None
        check("POST over HTTPS", status == 303 and location is not None
              and location.startswith("/prog/res/"), "%r %r" % (status, location))
        if location:
            status, headers, body = https(base + location.split("#")[0], client)
            check("the thread over HTTPS", status == 200
                  and "Encrypted by <b>BearSSL</b> in Moscow." in body.decode("utf-8", "replace"), repr(status))
    except (TimeoutError, EOFError, OSError) as e:
        check("TLS conversation", False, str(e))
    finally:
        m.close()
        server.shutdown()


def https(url, context, data=None, headers=None, timeout=180):
    """(status, headers, body) over HTTPS checked with context, no
    redirects followed."""
    opener = urllib.request.build_opener(NoRedirect, urllib.request.HTTPSHandler(context=context))
    req = urllib.request.Request(url, data=data, headers=headers or {})
    try:
        with opener.open(req, timeout=timeout) as r:
            return r.status, r.headers, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.headers, e.read()


def cd_boot(qemu, work, port, log, check):
    """The ISO alone in the CD drive: it boots, the system runs from the disk image
    in it, what it writes stays in memory until the next boot, and it installs onto
    an empty disk that then boots without the CD."""
    if not os.path.exists(ISO):
        print("SKIP no %s: moscow.mk makes it when xorriso is there" % ISO)
        return 0
    target = os.path.join(work, "cd_target.qcow2")
    r = subprocess.run([find_qemu_img(qemu), "create", "-f", "qcow2", target, "96M"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if r.returncode != 0:
        check("qemu-img makes a qcow2 disk", False, r.stderr.decode("utf-8", "replace"))
        return 1
    m = Machine(qemu, [], port, log, cdrom=ISO)
    serial = m.serial

    def say(line, timeout=120):
        serial.command(line)
        return clean(serial.output_to_prompt(timeout=timeout))

    try:
        boot = clean(serial.output_to_prompt(timeout=180))
        check("the ISO boots with no disk at all", "USSR Moscow kernel for amd64" in boot, boot)
        check("the CD's image is a disk", "disk:    /dev/hdc, 96 MiB, USSR live CD" in boot, boot)
        check("and it is the root", re.search(r"root:    /dev/hdc from sector \d+, Belarus", boot) is not None, boot)
        got = say('cat(_): "/etc/hostname"')
        check("files come off the CD", got == "moscow-install", got)
        say('writefile(_): "/home/live.txt" "kept in memory"')
        got = say('cat(_): "/home/live.txt"')
        check("a write goes to memory and reads back", got == "kept in memory", got)
        got = say("fsck(_):", timeout=300)
        check("the file system checks clean", re.search(r"\d+ directories, \d+ files", got) is not None, got)
        say('writefile(_): "/home/h.su" "print(_): 42\\n"')
        say('file_exists(f): "/bin/lenin.ru"')
        got = say("print(_): f")
        check("the ISO contains Lenin bytecode", got == "true", got)
        say('file_exists(f): "/bin/ussr"')
        if say("print(_): f") == "true":
            got = say('run(st): "ussr" "/home/h.su"', timeout=300)
            check("a Linux program of /bin runs from it", got == "42", got)
            got = say('lenin(_):', timeout=300)
            check("Lenin launches from the live CD", "usage: lenin" in got, got)
            got = say('lenin(_): "--no-config" "--stats" "--history" "/home/lenin-smoke.empty"', timeout=300)
            check("Lenin accepts arguments from the live CD", "no history in /home/lenin-smoke.empty" in got, got)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("CD conversation", False, str(e))
    finally:
        m.close()

    # the next boot: what was written is gone, and it installs
    m = Machine(qemu, [(target, "qcow2")], port + 1, log, cdrom=ISO)
    serial = m.serial
    try:
        boot = clean(serial.output_to_prompt(timeout=180))
        check("the CD is the root over an empty disk", "root:    /dev/hdc" in boot, boot)
        say('file_exists(f): "/home/live.txt"')
        got = say("print(_): f")
        check("nothing written is left after a reboot", got == "false", got)
        serial.command("install(_):")
        said = []
        for question, answer in ANSWERS[:1] + [(b"Install onto [/dev/hda]: ", "")] + ANSWERS[2:]:
            said.append(clean(serial.read_until(question, timeout=120)))
            serial.command(answer)
        said.append(clean(serial.output_to_prompt(timeout=1200)))
        text = "\n".join(said)
        check("it installs from the CD",
             "/dev/hdc  96 MiB  USSR live CD  (the install disk)" in text
             and "Done: /dev/hda boots USSR Moscow now." in text, text[-1500:])
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("CD install conversation", False, str(e))
    finally:
        m.close()

    # the installed disk, with no CD: stage 1 must not take it for one
    m = Machine(qemu, [(target, "qcow2")], port + 2, log)
    serial = m.serial
    try:
        boot = login(serial, first_boot=True) + "\n" + clean(serial.read_until(b"(a key: the shell)", timeout=120))
        serial.sock.sendall(b"\r")
        boot += "\n" + clean(serial.output_to_prompt(timeout=120))
        check("the disk installed from the CD boots alone",
             "root:    /dev/hda" in boot, boot)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("installed from CD conversation", False, str(e))
    finally:
        m.close()
    return 0


def install(qemu, disk, work, port, log, check, desktop=True):
    """Installs onto an empty qcow2 disk, then boots it alone."""
    target = os.path.join(work, "target.qcow2")
    r = subprocess.run([find_qemu_img(qemu), "create", "-f", "qcow2", target, "96M"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if r.returncode != 0:
        check("qemu-img makes a qcow2 disk", False, r.stderr.decode("utf-8", "replace"))
        return 0

    # --- 2. install(_): onto it, with 1 GiB to catch copy-time memory growth
    m = Machine(qemu, [(disk, "raw"), (target, "qcow2")], port, log, memory=1024)
    serial = m.serial
    try:
        boot = clean(serial.output_to_prompt(timeout=60))
        check("the second disk is there", "disk:    /dev/hdb, 96 MiB, QEMU HARDDISK" in boot, boot)
        serial.command("install(_):")
        displayed = serial.read_until(LICENSE_PROMPT, timeout=120)
        with open(os.path.join(ROOT, "LICENSE"), encoding="utf-8") as f:
            license_text = f.read().strip()
        check("the installer displays the full license",
              license_text in clean(displayed), clean(displayed))
        serial.command("")
        declined = clean(serial.output_to_prompt(timeout=30))
        check("the default declines the license",
              "License declined. Nothing changed." in declined, declined)
        serial.command("install(_):")
        said = []
        for question, answer in ANSWERS:
            said.append(clean(serial.read_until(question, timeout=120)))
            serial.command(answer)
        said.append(clean(serial.output_to_prompt(timeout=900)))
        text = "\n".join(said)
        check("the installer lists the disks",
              "/dev/hda  96 MiB  QEMU HARDDISK  (the install disk)" in text
              and "/dev/hdb  96 MiB  QEMU HARDDISK" in text, text)
        check("stalin makes the partition",
              re.search(r"1\* +8192 +196607 +188416 +92 MiB +belarus", text) is not None, text)
        check("it copies everything",
              re.search(r"\d+ files and directories copied; checking:", text) is not None
              and "  /src/ussr/src/belarus/" in text, text)
        check("the new file system checks clean",
              re.search(r"\n\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to \d+\n", text)
              is not None, text)
        check("the new disk is bootable",
              "Done: /dev/hdb boots USSR Moscow now." in text, text)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("installer conversation", False, str(e))
    finally:
        m.close()

    # --- 3. the installed disk, alone
    m = Machine(qemu, [(target, "qcow2")], port + 1, log)
    serial = m.serial
    try:
        # the desktop by default: a key on the serial line takes the shell
        boot = login(serial, first_boot=True) + "\n" + clean(serial.read_until(b"(a key: the shell)", timeout=60))
        serial.sock.sendall(b"\r")
        boot += "\n" + clean(serial.output_to_prompt(timeout=60))
        check("the installed system starts the desktop by default",
              "moscow: the desktop, Kremlin, in 3 seconds (a key: the shell)" in boot
              and "moscow: no desktop" in boot, boot)
        check("the installed disk boots",
              "root:    /dev/hda from sector 8192, Belarus 'comrade'" in boot
              and "USSR Moscow on kremlin, installed from ussr-install." in boot, boot)
        serial.command('ls(_): "/src/ussr/src/belarus"')
        listed = clean(serial.output_to_prompt())
        check("the installed disk includes the Belarus sources",
              all(re.search(r"^- +\d+  " + re.escape(name) + r"$", listed, re.M)
                  for name in ("README.md", "belarus.su")), listed)
        for line, want in [
            ('getenv(h): "HOSTNAME"', r""),
            ("print(_): h", r"kremlin"),
            ('cat(_): "/etc/hostname"', r"kremlin"),
            ('cat(_): "/etc/gui.conf"', r"screen=1024x768\ndesktop=on"),
            ('readfile(c): "/src/ussr/src/belarus/belarus.su"', r""),
            ("len(cl): c", r""),
            ("print(_): {cl > 10000}", r"true"),
            ("fsck(_):", r"\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to \d+"),
        ]:
            serial.command(line)
            got = clean(serial.output_to_prompt())
            check("installed: " + repr(line), re.fullmatch(want, got) is not None,
                  "  got: %r\n  want: %s" % (got, want))
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("installed disk conversation", False, str(e))
    finally:
        m.close()

    if desktop:
        m = Machine(qemu, [(target, "qcow2")], port + 2, log, monitor=port + 3)
        try:
            login(m.serial)
            started = clean(m.serial.read_until(b"moscow: starting the desktop, Kremlin", timeout=60))
            check("Kremlin autostarts from the initialized shell",
                  "USSR Unified Shell Script REPL" in started, started)
            deadline = time.monotonic() + 120
            visible = False
            while not visible and time.monotonic() < deadline:
                visible = kremlin_panel(m.pixels(work))
                if not visible:
                    time.sleep(1)
            check("the installed disk renders the desktop at boot", visible)
        except (TimeoutError, EOFError) as e:
            check("installed desktop startup", False, str(e))
        finally:
            m.close()
    return 0


def sata(qemu, disk, work, port, log, check):
    """SATA: the install disk on IDE installs onto an empty disk on an AHCI
    controller (/dev/sda), all of it written through ahci.inc; that disk
    then boots alone from the AHCI controller (the BIOS reads the boot
    files, the kernel's AHCI driver the root)."""
    target = os.path.join(work, "sata.qcow2")
    r = subprocess.run([find_qemu_img(qemu), "create", "-f", "qcow2", target, "96M"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if r.returncode != 0:
        check("qemu-img makes a qcow2 disk", False, r.stderr.decode("utf-8", "replace"))
        return
    answers = ANSWERS[:1] + [(b"Install onto [/dev/sda]: ", "")] + ANSWERS[2:]
    m = Machine(qemu, [(disk, "raw")], port, log, sata=[(target, "qcow2")])
    serial = m.serial
    try:
        boot = clean(serial.output_to_prompt(timeout=60))
        check("the AHCI disk is there", "disk:    /dev/sda, 96 MiB, QEMU HARDDISK" in boot, boot)
        serial.command("bdevices(d):")
        serial.output_to_prompt()
        serial.command("print(_): d")
        got = clean(serial.output_to_prompt())
        check("bdevices says SATA for it", "[`/dev/sda`,100663296,`virtual`,`SATA`,`QEMU HARDDISK`,512]" in got, got)
        serial.command("install(_):")
        said = []
        for question, answer in answers:
            said.append(clean(serial.read_until(question, timeout=120)))
            serial.command(answer)
        said.append(clean(serial.output_to_prompt(timeout=900)))
        text = "\n".join(said)
        check("the installer offers the SATA disk", "/dev/sda  96 MiB  QEMU HARDDISK" in text, text)
        check("it installs onto it, checked clean",
              re.search(r"\n\d+ directories, \d+ files, \d+ bytes; \d+ inodes", text) is not None
              and "Done: /dev/sda boots USSR Moscow now." in text, text)
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("SATA installer conversation", False, str(e))
    finally:
        m.close()

    m = Machine(qemu, [], port + 1, log, sata=[(target, "qcow2")])
    serial = m.serial
    try:
        boot = login(serial, first_boot=True) + "\n" + clean(serial.read_until(b"(a key: the shell)", timeout=120))
        serial.sock.sendall(b"\r")
        boot += "\n" + clean(serial.output_to_prompt(timeout=60))
        check("the SATA disk boots alone, its root on /dev/sda",
              "root:    /dev/sda from sector 8192, Belarus 'comrade'" in boot, boot)
        for line, want in [
            ('writefile(_): "/home/sata.txt" "written through AHCI"', r""),
            ('cat(_): "/home/sata.txt"', r"written through AHCI"),
            ("fsck(_):", r"\d+ directories, \d+ files, \d+ bytes; \d+ inodes, \d+ block map nodes, map depth up to \d+"),
        ]:
            serial.command(line)
            got = clean(serial.output_to_prompt())
            check("SATA: " + repr(line), re.fullmatch(want, got) is not None,
                  "  got: %r\n  want: %s" % (got, want))
        serial.sock.sendall(bytes([4]))
        serial.read_until(b"system halted", timeout=20)
    except (TimeoutError, EOFError) as e:
        check("SATA disk conversation", False, str(e))
    finally:
        m.close()


def find_ovmf(qemu):
    """OVMF's code and a variable store to copy: (code, vars or None), or None"""
    share = os.path.join(os.path.dirname(qemu), "share")
    for code, store in [
            (os.path.join(share, "edk2-x86_64-code.fd"), os.path.join(share, "edk2-i386-vars.fd")),
            ("/usr/share/qemu/edk2-x86_64-code.fd", "/usr/share/qemu/edk2-i386-vars.fd"),
            ("/usr/share/OVMF/OVMF_CODE_4M.fd", "/usr/share/OVMF/OVMF_VARS_4M.fd"),
            ("/usr/share/OVMF/OVMF_CODE.fd", "/usr/share/OVMF/OVMF_VARS.fd"),
            ("/usr/share/ovmf/OVMF.fd", None)]:
        if os.path.exists(code):
            return code, store if store and os.path.exists(store) else None
    return None


def uefi_drives(firmware, variables):
    code, store = firmware
    drives = ["-drive", "if=pflash,format=raw,readonly=on,file=" + code.replace(chr(92), "/")]
    if store:
        shutil.copyfile(store, variables)
        drives += ["-drive", "if=pflash,format=raw,file=" + variables.replace(chr(92), "/")]
    return drives


def uefi_xhci(qemu, work, port, log, check, desktop=True):
    firmware = find_ovmf(qemu)
    boot_image = os.path.join(ROOT, "build", "moscow", "moscow.img")
    loader = os.path.join(ROOT, "build", "moscow", "efi", "BOOTX64.EFI")
    if firmware is None or not all(os.path.isfile(p) for p in (boot_image, loader)):
        print("SKIP xHCI test needs OVMF, moscow.img and BOOTX64.EFI")
        return False

    esp = os.path.join(work, "xhci-esp")
    os.makedirs(os.path.join(esp, "EFI", "BOOT"))
    os.mkdir(os.path.join(esp, "boot"))
    shutil.copyfile(loader, os.path.join(esp, "EFI", "BOOT", "BOOTX64.EFI"))
    shutil.copyfile(boot_image, os.path.join(esp, "boot", "ussr.img"))
    for keyboard in (True, False):
        variables = os.path.join(work, "xhci_vars_%d.fd" % keyboard)
        extra = uefi_drives(firmware, variables) + [
            "-machine", "q35,i8042=off",
            "-drive", "format=raw,file=fat:rw:" + esp.replace(chr(92), "/"),
            "-device", "qemu-xhci,id=xhci",
            "-device", "usb-mouse,bus=xhci.0,port=1",
        ]
        if keyboard:
            extra += ["-device", "usb-kbd,bus=xhci.0,port=2"]
        label = "UEFI xHCI keyboard" if keyboard else "UEFI without a keyboard"
        try:
            m = Machine(qemu, [], port, log, monitor=port + 1, extra=extra)
        except (OSError, EOFError) as e:
            check(label, False, str(e))
            continue
        try:
            boot = clean(m.serial.output_to_prompt(timeout=60))
            ready = "Moscow runtime: xHCI USB keyboard ready" in boot
            summary = ("console: xHCI USB keyboard detected" if keyboard else
                       "console: no xHCI USB boot keyboard detected")
            check(label + " reaches the shell", ready == keyboard and summary in boot, boot)
            check(label + " detects the USB mouse",
                  "Moscow runtime: xHCI USB mouse ready" in boot, boot)
            if keyboard:
                # A long line exercises both the transfer and event ring wrap.
                m.keys('print(_): "USB-keyboard-ok-after-ring-wraz', hold_ms=40)
                m.monitor_command("sendkey ctrl-h 40")
                time.sleep(0.15)
                m.keys('p"\n', hold_ms=40)
                got = clean(m.serial.output_to_prompt())
                check("UEFI xHCI keystrokes and Ctrl-H execute a shell command",
                      "USB-keyboard-ok-after-ring-wrap" in got.splitlines(), got)
            else:
                m.serial.command('print(_): "serial-ok"')
                got = clean(m.serial.output_to_prompt())
                check("UEFI serial input works without a keyboard",
                      "serial-ok" in got.splitlines(), got)
        except (TimeoutError, EOFError) as e:
            check(label, False, str(e))
        finally:
            m.close()
        port += 2
    if desktop and os.path.isfile(ISO):
        uefi_usb_mouse(qemu, firmware, work, port, log, check)
    return True


def uefi_usb_mouse(qemu, firmware, work, port, log, check):
    extra = uefi_drives(firmware, os.path.join(work, "xhci_mouse_vars.fd")) + [
        "-machine", "q35,i8042=off",
        "-device", "qemu-xhci,id=mouse_xhci",
        "-device", "usb-mouse,bus=mouse_xhci.0",
        "-device", "qemu-xhci,id=keyboard_xhci",
        "-device", "usb-kbd,bus=keyboard_xhci.0",
    ]
    m = Machine(qemu, [], port, log, monitor=port + 1, cdrom=ISO, extra=extra)
    try:
        boot = clean(m.serial.output_to_prompt(timeout=60))
        if "gui:     Petersburg" not in boot:
            print("SKIP xHCI desktop test needs /lib/gui.so on the ISO")
            return
        check("UEFI finds the mouse and keyboard on separate xHCI controllers",
              all("xHCI USB " + device + " ready" in boot for device in ("mouse", "keyboard")), boot)
        m.keys('run(_): "kremlin"\n', hold_ms=40)
        deadline = time.monotonic() + 180
        while True:
            shot = m.pixels(work)
            if kremlin_panel(shot):
                break
            if time.monotonic() >= deadline:
                raise TimeoutError("Kremlin did not render")
            time.sleep(1)
        width, height, _ = shot

        def move(dx, dy):
            while dx or dy:
                x, y = max(-90, min(90, dx)), max(-90, min(90, dy))
                m.monitor_command("mouse_move %d %d" % (x, y))
                time.sleep(0.2)
                dx -= x
                dy -= y

        def click(button=1):
            m.monitor_command("mouse_button %d" % button)
            time.sleep(0.25)
            m.monitor_command("mouse_button 0")

        def menu_changed(before, after):
            return sum(pixel(before, x, y) != pixel(after, x, y)
                       for y in range(height - 250, height - 50)
                       for x in range(220)) > 1000

        def press(key):
            m.monitor_command("sendkey " + key + " 80")
            time.sleep(1)
            return m.pixels(work)

        def panel_focus_x(frame):
            stride = width * 3
            runs = []
            for y in range(height - 58, height):
                row = frame[2][y * stride:y * stride + min(width, 600) * 3]
                runs.extend((len(match[0]), match.start() // 3)
                            for match in re.finditer(rb"(?:\xff\xff\xff){30,}", row))
            return max(runs, default=(0, -1))[1]

        focused = [panel_focus_x(press("tab")) for _ in range(5)]
        check("USB Tab focuses Kremlin and four pins in order",
              focused[0] in (3, 6) and all(a < b for a, b in zip(focused, focused[1:])),
              repr(focused))
        check("USB Shift+Tab moves panel focus backward",
              panel_focus_x(press("shift-tab")) == focused[-2])
        press("tab")
        first = press("tab")
        check("USB Tab wraps panel focus back to Kremlin",
              panel_focus_x(first) == focused[0])
        check("USB Enter activates the focused Kremlin button",
              menu_changed(first, press("ret")))
        closed = press("esc")
        check("USB Ctrl+Esc opens the Kremlin menu",
              menu_changed(closed, press("ctrl-esc")))
        press("esc")
        check("USB Escape clears panel focus", panel_focus_x(press("esc")) < 0)

        move(50 - width // 2, height - 22 - height // 2)
        before = m.pixels(work)
        click()
        time.sleep(3)
        opened = m.pixels(work)
        check("USB mouse movement and click open the Kremlin menu", menu_changed(before, opened))
        move(350, -300)
        click()
        time.sleep(3)
        check("USB mouse release and a second click close the menu",
              menu_changed(opened, m.pixels(work)))

        def region(shot, x, y, width, height):
            stride = shot[0] * 3
            return b"".join(shot[2][row * stride + x * 3:row * stride + (x + width) * 3]
                            for row in range(y, y + height))

        move(56 - 400, 112 - (height - 322))
        before_middle = m.pixels(work)
        click(4)
        time.sleep(3)
        icon_area = (0, 0, 250, 200)
        check("USB middle click opens the Documents desktop folder",
              region(before_middle, *icon_area) != region(m.pixels(work), *icon_area))

        move(width - 50 - 56, height - 15 - 112)
        click()
        time.sleep(2)
        scale = 2 if focused[0] == 6 else 1
        title_x, title_y = width - 202 * scale, height - 206 * scale
        calendar_title = (title_x, title_y + 6 * scale, 176 * scale, 12 * scale)
        calendar_frame = m.pixels(work)
        check("USB click opens the Kremlin calendar",
              pixel(calendar_frame, title_x, title_y + 2 * scale) == (179, 38, 30))
        calendar = region(calendar_frame, *calendar_title)

        def scroll_month(delta, changed):
            m.monitor_command("mouse_move 0 0 %d" % delta)
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                time.sleep(0.5)
                title = region(m.pixels(work), *calendar_title)
                if (title != calendar) == changed:
                    return True
            return False

        check("USB wheel scroll changes the Kremlin calendar month", scroll_month(-1, True))
        check("USB wheel scroll in the opposite direction restores the month",
              scroll_month(1, False))
    except (TimeoutError, EOFError) as e:
        check("UEFI xHCI desktop input", False, str(e))
    finally:
        m.close()


def kremlin_panel(shot):
    width, height, _ = shot
    return width >= 640 and height >= 480 and pixel(shot, 80, height - 23) == (179, 38, 30)


def uefi(qemu, work, port, log, check):
    """The ISO under UEFI (OVMF): BOOTX64.EFI from the ISO's EFI system partition
    loads Moscow; the root is the image in memory (/dev/ram), the console the
    framebuffer; Kremlin runs and gives the screen back; Ctrl-D powers off."""
    if not os.path.exists(ISO):
        print("SKIP no %s: moscow.mk makes it when xorriso is there" % ISO)
        return
    fw = find_ovmf(qemu)
    if fw is None:
        print("SKIP no OVMF (UEFI for QEMU): install ovmf")
        return
    extra = uefi_drives(fw, os.path.join(work, "ovmf_vars.fd"))
    m = Machine(qemu, [], port, log, monitor=port + 1, cdrom=ISO, extra=extra)
    serial = m.serial
    try:
        boot = clean(serial.output_to_prompt(timeout=300))
        check("UEFI: BOOTX64.EFI finds the image on the CD", "Moscow UEFI: the image on the CD" in boot, boot)
        check("UEFI: the root is the image in memory",
              "disk:    /dev/ram, 96 MiB, USSR live CD" in boot
              and re.search(r"root:    /dev/ram from sector \d+, Belarus", boot) is not None, boot)
        serial.command('cat(_): "/etc/hostname"')
        got = clean(serial.output_to_prompt())
        check("UEFI: files come off it", got == "moscow-install", got)
        shot = m.pixels(work)
        bright = sum(1 for y in range(0, shot[1], 16) for x in range(0, shot[0], 4)
                     if max(pixel(shot, x, y)) > 128)
        check("UEFI: the console is on the framebuffer", bright > 50, "%d bright pixels" % bright)
        serial.sock.sendall(b'run(_): "kremlin"' + bytes([13]))
        end = time.time() + 600
        while True:
            shot = m.pixels(work)
            if kremlin_panel(shot):
                check("UEFI: Kremlin's desktop", True)
                break
            if time.time() > end:
                check("UEFI: Kremlin's desktop", False, "screen %dx%d" % (shot[0], shot[1]))
                break
            time.sleep(2)
        serial.buf = b""
        m.monitor_command("sendkey ctrl-q")
        time.sleep(5)
        m.monitor_command("sendkey ret")
        serial.output_to_prompt(timeout=300)
        time.sleep(2)
        shot = m.pixels(work)
        check("UEFI: Kremlin gives the screen back to the console",
              not kremlin_panel(shot), "screen %dx%d" % (shot[0], shot[1]))
        serial.sock.sendall(bytes([4]))
        try:
            m.proc.wait(timeout=60)
            check("UEFI: Ctrl-D powers off", True)
        except subprocess.TimeoutExpired:
            check("UEFI: Ctrl-D powers off", False)
    except (TimeoutError, EOFError) as e:
        check("UEFI conversation", False, str(e))
    finally:
        m.close()


if __name__ == "__main__":
    sys.exit(main())
