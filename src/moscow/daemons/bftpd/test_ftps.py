"""Exercise explicit FTPS against a throwaway daemon with test credentials."""
import ftplib
import hashlib
import io
import os
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile
import time
import unittest

HERE = Path(__file__).resolve().parent
CERTS = HERE.parents[3] / "tests/ryazan"


class ProtectedFTP(ftplib.FTP_TLS):
    def ntransfercmd(self, cmd, rest=None):
        raw, size = ftplib.FTP.ntransfercmd(self, cmd, rest)
        return self.context.wrap_socket(raw, server_hostname=self.host,
                                        session=self.sock.session), size


def check(port, cert, version=ssl.TLSVersion.TLSv1_3):
    ctx = ssl.create_default_context(cafile=str(cert))
    ctx.maximum_version = version
    ftp = ProtectedFTP(context=ctx, timeout=35)
    case = unittest.TestCase()
    with ftp:
        ftp.connect("127.0.0.1", port)
        with case.assertRaisesRegex(ftplib.error_perm, "534"):
            ftp.sendcmd("USER test")
        ftp.auth()
        with case.assertRaisesRegex(ftplib.error_perm, "530"):
            ftp.login("test", "bad")
        ftp.login("test", "local-fixture")
        with case.assertRaisesRegex(ftplib.error_perm, "536"):
            ftp.sendcmd("PROT C")
        with case.assertRaisesRegex(ftplib.error_perm, "536"):
            ftp.sendcmd("PASV")
        ftp.prot_p()
        for path in ["../secret", "/etc/bftpd.key", ".upload-hidden"]:
            with case.assertRaisesRegex(ftplib.error_perm, "550"):
                ftp.sendcmd("STOR " + path)
        payload = bytes(range(256)) * 35
        ftp.storbinary("STOR binary.dat", io.BytesIO(payload))
        case.assertEqual(ftp.size("binary.dat"), len(payload))
        names = ftp.nlst()
        case.assertIn("binary.dat", names)
        case.assertNotIn("link", names)
        with case.assertRaisesRegex(ftplib.error_perm, "550"):
            ftp.size("link")
        case.assertIn("binary.dat", dict(ftp.mlsd()))
        # A bare TCP close is not an authenticated end of upload.
        data = ftp.transfercmd("STOR binary.dat")
        data.sendall(b"truncated")
        data.close()
        with case.assertRaisesRegex(ftplib.error_temp, "426"):
            ftp.voidresp()
        result = io.BytesIO()
        ftp.retrbinary("RETR binary.dat", result.write)
        case.assertEqual(result.getvalue(), payload)
        ftp.storbinary("STOR empty", io.BytesIO())
        case.assertEqual(ftp.size("empty"), 0)
        raw, _ = ftplib.FTP.ntransfercmd(ftp, "RETR binary.dat")
        with ctx.wrap_socket(raw, server_hostname=ftp.host) as unrelated:
            case.assertFalse(unrelated.session_reused)
            case.assertEqual(unrelated.recv(1), b"")
        with case.assertRaisesRegex(ftplib.error_temp, "425"):
            ftp.voidresp()
        ftp.quit()


def fixture(root, port):
    (root / "ftp").mkdir()
    salt = os.urandom(16)
    digest = hashlib.pbkdf2_hmac("sha256", b"local-fixture", salt, 310000)
    (root / "bftpd.conf").write_text(f"test {port} {salt.hex()} {digest.hex()}\n")
    for ext in ("crt", "key"):
        src = CERTS / ("localhost.cert.pem" if ext == "crt" else "localhost.key.pem")
        (root / ("bftpd." + ext)).write_bytes(src.read_bytes())


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        fixture(root, port)
        (root / "ftp" / "link").symlink_to(root / "bftpd.key")
        subprocess.run(["cc", "-std=c11", "-DBFTPD_LOOPBACK", "-Wall", "-Wextra", "-Werror",
                        f'-DBFTPD_ETC="{root}"', f'-DBFTPD_ROOT="{root}/ftp"',
                        HERE / "bftpd.c", "-o", root / "bftpd", "-lssl", "-lcrypto"], check=True)
        with subprocess.Popen([root / "bftpd"]) as server:
            try:
                for _ in range(100):
                    try:
                        socket.create_connection(("127.0.0.1", port), timeout=1).close()
                        break
                    except ConnectionRefusedError:
                        time.sleep(.02)
                for version in (ssl.TLSVersion.TLSv1_2, ssl.TLSVersion.TLSv1_3):
                    check(port, root / "bftpd.crt", version)
                    print("PASS", version.name)
                assert not list((root / "ftp").glob(".upload-*"))
            finally:
                server.terminate()


if __name__ == "__main__":
    main()
