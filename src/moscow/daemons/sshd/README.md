# sshd integration

The daemon manager uses the name `sshd` and looks for its executable at
`/bin/daemons/sshd` or `/bin/daemons/sshd.ru`. This directory reserves the
source location for an SSH server. The Kaliningrad backend uses libssh2
as an SSH client. An SSH server backend and a bridge from authenticated
SSH channels to Moscow sessions are still required.

An end-to-end test must connect from Kaliningrad with a pinned host key,
reject invalid credentials, and attach an authenticated channel to a
Moscow console. The boot configuration leaves sshd disabled.
