# Moscow SSH server

The Moscow image installs the native daemon at `/bin/daemons/sshd`.
It uses an Ed25519 host key and authenticates one configured operator
account with a password. The operator can run USSR commands under the
daemon's identity. Treat this login as administrative access. Both
Moscow SSH endpoints require a CPU with working RDRAND.

## Configure a Moscow installation

Generate a dedicated host key and password verifier on a trusted build
host. The example uses TCP port 8080, which Moscow's default firewall
allows. Choose an unused port if another service listens there. For port
22, add `fw(_): "allow in tcp 22"` and `fw(_): "save"` in Rush.

```sh
umask 077
ssh-keygen -t ed25519 -N '' -f ssh_host_ed25519_key
python3 - <<'PY'
import getpass
import hashlib
import secrets

password = getpass.getpass("SSH operator password: ").encode()
if not password or len(password) > 1024:
    raise SystemExit("Password must contain 1–1024 bytes")
salt = secrets.token_bytes(16)
digest = hashlib.pbkdf2_hmac("sha256", password, salt, 310_000)
with open("sshd.conf", "x", encoding="ascii") as config:
    print("operator", 8080, salt.hex(), digest.hex(), file=config)
PY
```

Install the generated files at `/etc/ssh_host_ed25519_key` and
`/etc/sshd.conf` with mode `0600`. On an offline Moscow disk image,
use Belarus `put IMAGE LOCAL_FILE /etc/FILENAME` followed by
`chmod IMAGE /etc/FILENAME 0600`. Keep the private key and verifier
out of shared installation images. Use the public key to obtain the
hex fingerprint Kaliningrad expects:

```sh
awk '{print $2}' ssh_host_ed25519_key.pub | base64 -d | sha256sum
```

## Manage and connect

From a Moscow master-admin Rush prompt:

```text
daemon(_): "sshd start"
daemon(_): "sshd status"
daemon(_): "sshd restart"
daemon(_): "sshd stop"
```

Add `sshd` on its own line in `/etc/daemons.conf` to start it on boot.
The stock image leaves this disabled and ships without credentials.

From Kaliningrad on another Moscow system, substitute the server's IPv4
address and the 64-character fingerprint:

```text
kal(): "192.0.2.10" "operator" 8080 "HOST_KEY_SHA256_HEX"
```

The remote prompt accepts one line of USSR code at a time. Variables,
environment settings, and the working directory stay available for the life
of the authenticated SSH connection. Type `exit` or Ctrl+D at an empty
prompt to close the shell channel.

```text
ussr> set(total): 40
ussr> add(total): total 2
ussr> print(_): total
42
```

SSH `exec` requests run USSR source and return the interpreter's exit
status. Successive shell or exec channels on the same connection share
session state. A new connection starts its own interpreter. An
authenticated connection can wait idle between commands or channels.
The daemon serves one connection at a time.

For example, from a client with the server's host key trusted:

```sh
ssh -p 8080 operator@192.0.2.10 'print(_): "Hello, world!"'
```

## SCP transfers

The same authenticated SSH listener accepts single-file SCP uploads and
downloads. Use [Kaliningrad --scp](../../../kaliningrad/README.md#copy-a-file-over-ssh)
or OpenSSH with `-O` to request the original SCP protocol.

```sh
scp -O -P 8080 build.ru operator@192.0.2.10:/build.ru
scp -O -P 8080 operator@192.0.2.10:/build.ru copy.ru
```

Supply absolute remote filenames with existing parents. Directories,
wildcards, recursion, timestamp preservation and SFTP are unsupported.
The SSH operator has administrative access. For a separate file-only
login restricted to `/ftp`, configure [bftpd](../bftpd/README.md).
