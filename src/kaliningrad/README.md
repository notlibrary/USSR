# Kaliningrad

Kaliningrad opens a remote SSH shell from the current console.

## Linux and Windows

Install OpenSSH Client and make sure `ssh` is on `PATH`. From the
repository root:

    ussr src/kaliningrad/kal.su server.example alice
    ussr src/kaliningrad/kal.su server.example alice 2222

Kaliningrad passes the arguments directly to OpenSSH and returns its exit
status. OpenSSH handles host verification, authentication, configuration,
and terminal I/O.

## Moscow

A Linux build of the Moscow ISO includes `/bin/kal.ru` and the static
libssh2 backend. At the Rush prompt in a master-admin session:

    kal(): "192.0.2.10" "alice" 22 "HOST_KEY_SHA256_HEX"

Use the server's IPv4 address and replace the final argument with the
64-character SHA-256 hex digest of its SSH host public key. Obtain it
from the server's trusted console or administrator. On a Linux server,
for an Ed25519 host key:

    awk '{print $2}' /etc/ssh/ssh_host_ed25519_key.pub | base64 -d | sha256sum

Use the digest of the host key the server and client negotiate. A mismatch
ends the connection before password entry. Moscow supports password
authentication and an interactive remote terminal. Press Ctrl-] to
disconnect locally. Its backend requires a CPU with working RDRAND.

With Paramiko installed for Python, run the SSH integration test after
building the ISO:

    python src/moscow/tools/kal_test.py --qemu qemu-system-x86_64 --uefi

## Copy a file over SSH

Use `kal --scp SOURCE DESTINATION [PORT]` with one local file and one
`USER@HOST:/absolute/path`. Specify the full destination filename. Its
parent directory must exist. Remote paths support letters, digits,
underscores, dots, hyphens and slashes. Only one regular file is copied
at a time. A successful copy replaces an existing destination.

On Linux and Windows install OpenSSH with legacy SCP support (`scp -O`).
OpenSSH handles authentication and host key verification. For example,
with the [Moscow SSH daemon](../moscow/daemons/sshd/README.md) on port 8080:

```sh
ussr src/kaliningrad/kal.su --scp build.ru operator@192.0.2.10:/home/operator/build.ru 8080
ussr src/kaliningrad/kal.su --scp operator@192.0.2.10:/home/operator/build.ru copy.ru 8080
```

On Moscow, supply the port and trusted host key fingerprint after the two
paths. Kaliningrad verifies the host key before requesting the password.

```ussr
kal(rc): "--scp" "/build.ru" "operator@192.0.2.10:/build.ru" 8080 "HOST_KEY_SHA256_HEX"
kal(rc): "--scp" "operator@192.0.2.10:/build.ru" "/copy.ru" 8080 "HOST_KEY_SHA256_HEX"
print(_): rc
```

Zero means success. A Moscow receiver stages the bytes in a private file
and installs it after the sender confirms the transfer. Permission bits
and timestamps are not copied. Set executable permissions separately.
