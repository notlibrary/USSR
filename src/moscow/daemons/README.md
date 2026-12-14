# Moscow daemons

Put a foreground service executable at `/bin/daemons/NAME` (static
x86-64 PIE) or `/bin/daemons/NAME.ru` (Moscow bytecode). Moscow supplies
no service arguments. The service can read its own configuration.
A master admin can manage it from Rush:

    daemon(id): "NAME start"
    daemon(id): "NAME status"
    daemon(id): "NAME restart"
    daemon(_): "NAME stop"

Start is idempotent for a running service. Restart stops the old task
before launching a new one. Start, restart and status return the running
task ID or -1. Stop returns 0 after stopping the task or if it was already
stopped. Services run as Moscow tasks and exit normally when their
program ends.

List each service to start in `/etc/daemons.conf`, one name per line.
Blank lines and comments after `#` are accepted. The default file enables
`crond`. Moscow starts enabled daemons before console login,
with autostart skipped in single-user mode.

The Linux image build includes [sshd](sshd/README.md) when CMake is
available. Configure a host key and operator password before enabling it.
The SSH operator can also copy files with Kaliningrad `--scp`.
For a separate, directory-restricted login use [bftpd](bftpd/README.md)
with explicit FTP over TLS.

## Cron

Put schedules in `/etc/crontab.su`. A USSR
[advanced control block](../../../docs/USSR_USER_MANUAL.md#advanced-control-blocks)
has two command lists. The first, introduced by `@[`, is the control list.
Its commands take the second list as their parameter. In a Moscow crontab,
put one `cron(_): "interval from anchor"` command in the control list. It runs the
second list in order when the interval is due. Define helpers above the
blocks that call them.

```text
@[ cron(_): "1d from 19h0min" ]
[ brush_teeth(_): ]

@[ cron(_): "1y from 6M0d" ]
[ print(_): "June 1" ]
```

| Suffix | Unit | UTC boundary |
| --- | --- | --- |
| `m` | Minute | Start of the minute |
| `h` | Hour | Start of the hour |
| `d` | Day | Midnight |
| `w` | Week | Monday at midnight |
| `M` | Calendar month | First day at midnight |
| `y` | Calendar year | January 1 at midnight |

Use a positive integer before the suffix. All anchors are UTC:

- For intervals up to and including one day, use `HhMINmin`. The hour is
  0–23 and the minute is 0–59. `1d from 19h0min` runs every day at 19:00.
- For longer intervals, use `<month>M<day-offset>d`. January is month 1
  and the first day of the month has offset 0. `1y from 6M0d` runs every
  June 1 at midnight. `1y from 6M5d` runs every June 6 at midnight.
  A calendar occurrence whose day falls past the end of its month runs on
  the last day of that month.

The anchor sets the phase relative to 1970. Minutes, hours, days, and
weeks repeat at fixed intervals. Months and years follow the calendar.
Schedules without `from` still use the UTC boundaries in the table.
The daemon reads the current crontab at each minute boundary. It runs each
due block once per scan, even if a forward clock jump crossed several
boundaries. Downtime is skipped when the daemon starts or restarts.

The stock crontab is empty. Jobs use the native `/bin/ussr` interpreter and
run as system tasks with empty standard input. Use absolute paths for files
and keep the crontab and any included files under administrator control.

```text
daemon(_): "crond status"
daemon(_): "crond stop"
daemon(_): "crond start"
daemon(_): "crond restart"
```

Remove `crond` from `/etc/daemons.conf` to disable startup on boot.

## Network time

`ntpd` is an NTP client daemon. It updates Moscow's UTC wall clock for
`date(_):`, `time(now):`, native programs, and cron. Synchronization
steps the in-memory clock at whole-second resolution and leaves the
hardware RTC and monotonic uptime unchanged.

```text
daemon(_): "ntpd start"
date(_):
daemon(_): "ntpd status"
daemon(_): "ntpd restart"
daemon(_): "ntpd stop"
```

Add `ntpd` to `/etc/daemons.conf` for startup on boot. With no
`/etc/ntpd.conf`, the daemon queries `pool.ntp.org` on UDP port 123.
To override it, put a single IPv4 address or hostname in
`/etc/ntpd.conf`, optionally followed by a UDP port. Use a time
source you trust. The server exchange uses unauthenticated NTP.

## DNS forwarding

`dnsd` listens on IPv4 UDP port 53 and forwards DNS queries to the
upstream resolver supplied by DHCP. Set a different upstream by
putting one IPv4 address in `/etc/dnsd.conf`, optionally followed by
a UDP port. Restart the daemon after changing that file.

Start the daemon and allow DNS requests from the clients' subnet.
Replace the example subnet with your LAN's CIDR:

```text
daemon(_): "dnsd start"
fw(_): "allow in udp 53 from 192.168.1.0/24"
fw(_): "save"
```

Set clients' DNS server to Moscow's IPv4 address. From a client with
`dig`, run `dig @192.168.1.10 example.org` using Moscow's actual IP.
Use `daemon(_): "dnsd status"`, `"dnsd stop"`, or `"dnsd restart"`
to manage the service. Add `dnsd` to `/etc/daemons.conf` for boot startup.
The stock image keeps it disabled and blocks inbound DNS.

The forwarder relays upstream records and return codes. It handles UDP
responses up to 512 bytes, signals truncation for larger responses,
and has no TCP listener, local zones, or cache.

## SMTP delivery

`smtpd` accepts mail from other machines and delivers it to local
Maildirs. Mailboxes are defined in `/etc/smtpd.conf` independently of
Moscow login accounts. The first line is the mail domain and TCP port.
Each following line names one mailbox. For example:

```text
mail.example.org 25
letters
news
```

This accepts mail for `letters@mail.example.org` and
`news@mail.example.org`. Mail for `postmaster` goes to a configured
`postmaster` mailbox or to the first mailbox in the file.

```text
daemon(_): "smtpd start"
daemon(_): "smtpd status"
daemon(_): "smtpd restart"
daemon(_): "smtpd stop"
```

Allow TCP port 25 in Murmansk for the networks that should send mail,
and add `smtpd` to `/etc/daemons.conf` if it should start at boot.
An external mail sender needs a reachable IPv4 address for the
server and the domain's MX record pointing at its hostname.

Delivered messages appear under `/var/mail/<mailbox>/new`.
`/var/mail` must be private (mode `0700`), and the daemon creates it
with that mode on a fresh system. It accepts one connection at a time
and messages up to 256 KiB. This release provides inbound plaintext
SMTP. Outbound relay, authenticated submission, STARTTLS, and remote
mailbox access through IMAP or POP are outside its scope.

## ROUND

Use [round_deploy](../../novgorod/deploy/README.md#standalone-moscow) to
configure HTTPS from PEM files under `/home/ted` and start the packaged
Novgorod forum. Manage it with `daemon(_): "round start"`, `"round stop"`,
`"round restart"` and `"round status"`. Add `round` to `/etc/daemons.conf`
only after setup. Data lives in `/var/round`.
