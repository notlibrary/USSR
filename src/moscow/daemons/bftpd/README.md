# bftpd — Best File Transfer Protocol Daemon

Moscow's explicit FTPS service accepts one operator at a time. It exposes
regular files in `/ftp` through a single flat FTP directory. A successful
STOR replaces the named file. A failed or interrupted transfer discards
its temporary file. Uploads are limited to 16 MiB each and require
enough free space for the temporary copy. Hidden names, nested paths,
active FTP, anonymous access and cleartext transfers are disabled.

## Configure an installation

Use an installed, writable Belarus filesystem. Enable RDRAND in the VM.
The image includes the service without passwords, private keys or an
autostart entry. Keep the FTPS account separate from the administrative
[SSH account](../sshd/README.md).

On a trusted machine, create a password verifier for the user `files`.
The first port is the control port. The next port is reserved for passive
data connections. Use a port between 1 and 65534.

```sh
umask 077
python3 - <<'PY'
import getpass, hashlib, secrets
password = getpass.getpass("FTPS password for files ").encode()
if not 1 <= len(password) <= 1024:
    raise SystemExit("Expected 1 to 1024 bytes")
salt = secrets.token_bytes(16)
digest = hashlib.pbkdf2_hmac("sha256", password, salt, 310000)
with open("bftpd.conf", "x", encoding="ascii") as f:
    print("files", 2121, salt.hex(), digest.hex(), file=f)
PY
```

Install a PEM certificate chain for the server's hostname as
`/etc/bftpd.crt` and its matching unencrypted PEM private key as
`/etc/bftpd.key`. Keep both the verifier and key private. For example,
run the following from the project root against an **offline** image.
Replace the paths with your own. Keep all secrets outside the source tree.

```sh
set -e
image=/path/to/installed.img
secrets=/path/to/private-directory
belarus() { op="$1"; shift; ./ussr src/belarus/belarus.su "$op" "$image" "$@"; }
belarus mkdir /ftp
belarus chmod /ftp 0700
for name in bftpd.conf bftpd.crt bftpd.key; do
    belarus put "$secrets/$name" "/etc/$name"
    belarus chmod "/etc/$name" 0600
done
```

In Rush, allow both TCP ports from the client network. Replace the
example subnet with your own. If using NAT, forward both ports unchanged.

```ussr
fw(_): "allow in tcp 2121-2122 from 192.0.2.0/24"
fw(_): "save"
daemon(_): "bftpd start"
daemon(_): "bftpd status"
```

Use `daemon(_): "bftpd restart"` after changing the certificate or
password. Use `daemon(_): "bftpd stop"` to stop it. Add a line containing
`bftpd` to `/etc/daemons.conf` for automatic startup.

## FileZilla

In Site Manager select FTP, **Require explicit FTP over TLS**, the
certificate hostname, port 2121, user `files`, and Ask for password.
Select passive transfer mode, binary file type and one simultaneous
connection. Verify the server certificate. Use EPSV behind NAT or set
the client to use the control peer's IP address for passive connections.

The server requires TLS 1.2 or later, PBSZ 0, PROT P, and TLS session reuse
on each data connection from the same IPv4 address. A 425 response can
indicate a blocked passive port or a client opening a fresh TLS session.
The available operations include LIST, NLST, MLSD, SIZE, STOR and RETR.
Directory creation, delete, resume and rename are unavailable. A client
using temporary remote filenames must disable that feature.

## Tests

Run `python3 src/moscow/daemons/bftpd/test_ftps.py` on Linux with OpenSSL
development headers, a C compiler and RDRAND. After building a Moscow
image with native programs, run `python3 src/moscow/tools/transfer_test.py`
with QEMU and OpenSSH installed. It uses temporary disk copies and the
repository's test certificates. Never deploy the test credentials.
