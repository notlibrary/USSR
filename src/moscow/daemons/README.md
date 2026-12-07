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

## Cron

Put schedules in `/etc/crontab.su`. A USSR
[advanced control block](../../../docs/USSR_USER_MANUAL.md#advanced-control-blocks)
has two command lists. The first, introduced by `@[`, is the control list.
Its commands take the second list as their parameter. In a Moscow crontab,
put one `cron(_): "interval"` command in the control list. It runs the
second list in order when the interval is due. Define helpers above the
blocks that call them.

```text
@[ cron(_): "1d" ]
[ brush_teeth(_): ]
```

| Suffix | Unit | UTC boundary |
| --- | --- | --- |
| `m` | Minute | Start of the minute |
| `h` | Hour | Start of the hour |
| `d` | Day | Midnight |
| `w` | Week | Monday at midnight |
| `M` | Calendar month | First day at midnight |
| `y` | Calendar year | January 1 at midnight |

Use a positive integer before the suffix. Multi-unit intervals count
from January 1, 1970 UTC, with weeks counted from the Monday of that week.
For example, `15m` fires at minutes 00, 15, 30, and 45.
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
