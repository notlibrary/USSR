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
Blank lines and comments after `#` are accepted. The file is empty of
enabled services by default. Moscow starts them before console login,
with autostart skipped in single-user mode.

The Linux image build includes [sshd](sshd/README.md) when CMake is
available. Configure a host key and operator password before enabling it.
