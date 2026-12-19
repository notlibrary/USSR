# China

China is one USSR package containing native Moscow command-line programs.
Each command is built into a separate `.ru` under `/bin` on the live ISO
and on the installed system. From Rush, use `china():` to list the commands and
`NAME(): [arguments ...]` to launch one.

    head(_): "/etc/motd" 3
    grep(): "^screen=" "/etc/gui.conf"
    mkdir(): "/home/notes"
    cd(): "/home/notes"
    /bin/pwd.ru():

China uses its own argument conventions. File names are relative to the
current Belarus directory unless they start with `/`.

| Command | Operands and behavior |
| --- | --- |
| `head`, `tail` | `FILE [LINES]`, default 10 |
| `chmod`, `chown` | `chmod [-R] MODE PATH` changes octal permissions. Use `chmod(): "-R" 755 "/path"` in Rush to include all descendants. `chown OWNER PATH` changes the owner. |
| `stat` | `PATH`, print mode, owner, and path |
| `cal` | Show the current month, starting on Sunday, using the same clock as `date`. |
| `cat` | `FILE ...`, display text in order |
| `more`, `less` | `FILE`, Space or Enter to advance, q to quit, b to go back in less |
| `grep` | `REGEX FILE`, statuses 0 for a match, 1 for no match, 2 for an error |
| `ps` | List Moscow tasks |
| `kill` | `TASK_ID`, stop a Moscow task |
| `ls`, `tree` | `[PATH]`, default current directory |
| `df` | Report Belarus root capacity |
| `dd` | `if=FILE of=/dev/DISK [bs=BYTES]`, write a binary image to a whole disk |
| `du` | `[PATH]`, total logical file bytes under the path |
| `mount` | Show the active Belarus root and its start sector |
| `dmesg` | Show the runtime and kernel boot log captured before Rush starts, up to 4 KiB |
| `mv`, `cp` | `FROM TO`, accept a directory as the destination, refuse to replace an existing entry. `cp` copies individual files, including binary files. |
| `rm` | `FILE ...`, remove files |
| `mkdir`, `rmdir` | `DIRECTORY`, create a directory and its parents or remove an empty directory |
| `cd`, `pwd` | `cd [DIRECTORY]` changes Rush's current directory, defaulting to HOME. `pwd` prints it. |
| `who`, `whoami` | Display the kernel console identity |
| `reguser` | `USERNAME [ROLE]`, create an account from a master-admin session. The default role is `user`. Creates a private home in `/home/USERNAME`. |
| `passwd` | Reports that password changes are unavailable |
| `date` | UTC clock as ISO 8601, or seconds since the epoch with `epoch` |
| `uname`, `uptime` | Show system identity or elapsed time since boot |
| `echo` | Print arguments separated by spaces |
| `touch` | `FILE`, create an empty file if absent and preserve an existing file |
| `wc` | `FILE`, count text lines (including a final unterminated line) and bytes |
| `make` | `[TARGET]` or `FILE TARGET` in one string. Defaults to `Makefile` and `all`. |

### Flash a USB drive

Connect the destination before Moscow starts. Use `bdevices(disks):` and
`print(_): disks` in Rush to check the device name and capacity. Moscow
assigns `/dev/sdi` to its xHCI USB mass-storage disk. Run as the master
administrator and replace the example input path with the downloaded file.

    dd(_): "if=/home/ted/Downloads/USSR.iso" "of=/dev/sdi" "bs=4096"

The write starts at byte zero and overwrites the destination's partition
table and data. Only use a disk you intend to erase. The input must be
nonempty, a multiple of 512 bytes and no larger than the destination.
`bs` defaults to 512 and accepts multiples of 512 through 32768.
The active Belarus root and `/dev/ram` are refused. A successful
USB write includes a cache flush. Wait for the byte count before removing
the drive.

### Make

    make(_):
    make(_): "clean"
    make(_): "rules.mk all"

China's Make is written in USSR. It reads GNU Make-style target rules
with tab-indented recipes, variable assignments, `.PHONY`, order-only
prerequisites, and single-percent pattern rules. It uses the Belarus
timestamps to skip up-to-date targets. Recipes can use `$@`, `$<`,
`$^`, `$?`, `$|`, and `$*`.

With `/bin/sh` installed, recipes run through `sh -c`. Otherwise they
invoke single Moscow commands directly, with basic `echo >` and
`echo >>` redirects. GNU Make functions, include directives, built-in
rules, parallel jobs, and full shell syntax on a stock Moscow image
are outside this implementation.

The text commands take file operands and expect text without NUL bytes.
The live ISO mounts its Belarus root in RAM, so edits last until reboot.

Run the live ISO checks after building with `make -f moscow.mk iso`:

    python src/moscow/tools/china_test.py --qemu qemu-system-x86_64
