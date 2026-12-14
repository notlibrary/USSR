# Deploying ROUND

## Standalone Moscow

Build the Moscow image with `make -f moscow.mk img` including BearSSL
(`/lib/tls.so`, built with Clang and ld.lld). Both the disk and ISO layouts
include `/bin/daemons/round.ru`, `/bin/round_deploy.ru` and the web assets
under `/etc/round/static`. Install Moscow on a writable disk in the VM or on
the physical machine. A live CD's RAM filesystem loses changes at reboot.
No Linux services, Apache or PostgreSQL are required on the server.

Use the master admin account `ted`. Put the PEM files in `/home/ted` or
up to two directories below it. Use `fullchain.pem` with `privkey.pem`,
`cert.pem` with `privkey.pem` or `key.pem`, or matching `NAME.crt` or
`NAME.pem` with `NAME.key`. Supply the actual files and an unencrypted key.
Check that the key matches the certificate and the chain is valid for
your hostname. The deployment check only loads the PEMs into BearSSL.

At the Rush prompt run

```ussr
round_deploy(_):
daemon(_): "round status"
```

This selects one pair, restricts the key to mode 0600 and `/var/round`
to 0700, writes the port and paths to `/etc/round.conf`, and restarts
ROUND. When the TCP allow rule is missing, deployment adds it and saves
the current Murmansk rules. Check earlier deny rules and any VM port
forwarding. Open `https://YOUR-HOST/board/`. To choose another port or
narrow the search when multiple pairs exist, use e.g.
`round_deploy(_): 8443 "/home/ted/forum"`. Remove obsolete firewall rules
manually when changing ports.

```ussr
daemon(_): "round stop"
daemon(_): "round start"
daemon(_): "round restart"
daemon(_): "round status"
```

After replacing certificates at the same paths, restart ROUND. For automatic
startup add a line containing `round` to `/etc/daemons.conf` after deployment.
Back up `/var/round` while stopped. Dubna KV stores posts and the next
number in `posts.kv`. Board configuration, images and thumbnails live
alongside it. One task processes HTTPS connections serially.

Run `python3 src/moscow/tools/round_test.py` from the checkout to exercise
deployment, HTTPS posting, stop/start and reboot on a disposable disk copy.

## Ubuntu

Run the installer from the USSR checkout as the user who will own the
board data. It uses `sudo` for system packages, PostgreSQL setup and
service installation.

```sh
DOMAIN=forum.example.org sh src/novgorod/deploy/install.sh
```

The installer builds the OpenSSL-enabled USSR runtime, compiles Ukraine,
Ryazan, Novgorod, Dubna and Omsk separately, and links them into
`build/novgorod/ROUND.ru`. Ukraine's `init` starts the Novgorod board.
The `round.service` unit runs the linked program and serves HTTPS directly
on port 443. During migration, the installer disables the old
`novgorod.service` and stops and disables `apache2.service` before
starting ROUND. Sites that Apache previously served go offline.

## Certificates

The installer reads the existing Certbot certificate and key from
`/etc/letsencrypt/live/<certificate-name>/fullchain.pem` and `privkey.pem`.
It checks the hostname, expiry and key before stopping Apache. Systemd
loads the files as private service credentials and the installer adds a
Certbot deployment hook that restarts ROUND after the selected
certificate renews.

If the certificate was set up to renew through Apache, switch it to a
Certbot authenticator that can run independently. For ordinary HTTP-01
validation with public port 80 available, Certbot 2.3 or newer supports
reconfiguring the existing certificate. Use the name shown by
`sudo certbot certificates`.

```sh
sudo certbot reconfigure --cert-name forum.example.org --standalone
```

Use a DNS authenticator for wildcard certificates. ROUND listens for
HTTPS only.

## PostgreSQL

By default the installer provisions a PostgreSQL role and database both
named `novgorod`. If the role already exists, the installer uses its
existing password and leaves the role untouched. Set `PGPASSWORD` for
the first install when using an existing role, or set it in
`~/.novgorod/db.env`. The file is private and retained across updates.
The role needs permission to create Novgorod's tables in the database.

## Settings

| Variable | Default |
| --- | --- |
| `DOMAIN` | The Certbot certificate name. Set it explicitly if the name differs from the public hostname. |
| `CERT_NAME` | `DOMAIN`, or the sole certificate under `/etc/letsencrypt/live` if neither variable is set. |
| `HOST` | `0.0.0.0` (all IPv4 interfaces) |
| `PORT` | `443` |
| `PREFIX` | `/board` |
| `DATA` | `~/novgorod-data` |
| `DB_USER`, `DB_NAME` | `novgorod` |
| `BRANCH` | `main`. Use `BRANCH=` to build the current checkout. |
| `NO_SYSTEMD` | Set to `1` to run in the background on port `8443` by default. This mode makes private certificate copies in `~/.novgorod` and requires restarting the process with fresh copies after renewal. |

## Moderation and updates

Add `NOVGOROD_ADMIN_HASH` to `~/.novgorod/db.env` with the hex SHA-256
of the moderator password. Restart ROUND with `sudo systemctl restart
round` and open `https://forum.example.org/board/mod` for **Delete post**
and **Delete post and ban**. ROUND uses the connecting client's IP.
Keep `NOVGOROD_BAN_KEY` across updates to preserve existing bans.

Rerun the installer with the same settings to update. Boards are in
`~/novgorod-data/boards.txt`, images in `~/novgorod-data/img`, and posts
in PostgreSQL. Use `journalctl -u round -e` for service logs.

## Backups

```sh
pg_dump -h 127.0.0.1 -U novgorod novgorod > novgorod.sql
tar czf novgorod-data.tgz -C ~ novgorod-data
```
