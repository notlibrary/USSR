# USSR programming language CHANGELOG

## [0.5.2] - 2026-12-16

### Moscow and KHV

- Moscow adds experimental AMD-V virtualization through KHV. The Control
  Room opens from Kremlin on eligible bare-metal hosts or via `kvh(_):`
  in Rush. Each guest uses a UNO configuration under `/home/ted/khv`.
  KHV supports up to 512 MiB of guest RAM, supplied SeaBIOS ROMs, bootable
  ISO images over virtual ATAPI, and x86-64 guests.
  [#236](https://github.com/notlibrary/USSR/pull/236)–[#240](https://github.com/notlibrary/USSR/pull/240)
- KHV now reaches the normal Tiny Core 17.1 shell with 512 MiB. This work
  adds the long-mode handoff, virtual interrupt and timer handling, syscall
  registers, and CPU feature reporting compatible with glibc. The Control
  Room can switch between serial output and an 80×25 VGA text console
  with basic PS/2 keyboard input. In QEMU, typing `uname` at the regular
  Tiny Core prompt returned `Linux`.
  [#241](https://github.com/notlibrary/USSR/pull/241)–[#244](https://github.com/notlibrary/USSR/pull/244)
- Moscow adds virtual consoles, English and Russian keyboard layouts,
  and a reboot path for machines without a legacy keyboard controller.
  The installer adds a license prompt.
  [#181](https://github.com/notlibrary/USSR/pull/181) · [#185](https://github.com/notlibrary/USSR/pull/185) · [#186](https://github.com/notlibrary/USSR/pull/186)
- Moscow resolves hostnames using DHCP-provided DNS, waits for Ethernet
  carrier before requesting a lease, and retries DHCP after falling back
  to a static address. BearSSL loads the complete CA bundle for HTTPS.
  [#194](https://github.com/notlibrary/USSR/pull/194)–[#196](https://github.com/notlibrary/USSR/pull/196) · [#202](https://github.com/notlibrary/USSR/pull/202)
- Moscow adds a system-wide clipboard. Novosibirsk, Siberia and Tula
  exchange plain text with Ctrl+C, Ctrl+X and Ctrl+V. Mbltishi copies
  selections and pastes on right-click. Kremlin supports copying,
  cutting and pasting selected filesystem items.
  [#201](https://github.com/notlibrary/USSR/pull/201)

### Networking and services

- Moscow adds `daemon(_):` for service lifecycle and boot configuration.
  Its SSH server supports authenticated consoles, remote command
  execution, and interpreter state that persists across commands in
  a session.
  [#205](https://github.com/notlibrary/USSR/pull/205) · [#223](https://github.com/notlibrary/USSR/pull/223) · [#226](https://github.com/notlibrary/USSR/pull/226)
- Moscow starts cron by default. `/etc/crontab.su` uses USSR advanced
  control blocks for recurring commands, with time or calendar anchors.
  Moscow also adds NTP, a DNS forwarding server, and an SMTP daemon
  for network mail delivery.
  [#206](https://github.com/notlibrary/USSR/pull/206)–[#210](https://github.com/notlibrary/USSR/pull/210)
- Moscow adds explicit FTPS through `bftpd`. Kaliningrad adds SCP over
  SSH with `--scp`, including transfers to the Moscow SSH server.
  [#234](https://github.com/notlibrary/USSR/pull/234)
- Novgorod serves original uploaded images as files, generates JPEG
  thumbnails, and adds authenticated moderation for deleting posts and
  banning posters. The standalone ROUND service combines Novgorod with
  its dependencies and serves HTTPS directly. Ubuntu deployment uses
  Certbot certificates and a `round` systemd service. Moscow ships
  `round.ru` and a USSR deployment script that uses Dubna KV and
  looks for TLS certificates under `/home/ted`.
  [#204](https://github.com/notlibrary/USSR/pull/204) · [#225](https://github.com/notlibrary/USSR/pull/225) · [#235](https://github.com/notlibrary/USSR/pull/235)

### Desktop applications

- Kazan adds HTTP and HTTPS browsing through Ryazan, with a scrollable
  Petersburg canvas, selectable and copyable text, headings, links,
  and basic forms including forum posts. It renders PNG, JPEG and GIF,
  and improves CSS and multicolumn layout. The browser engine now
  builds a DOM, applies CSS rules, and compiles a subset of JavaScript
  into validated WebAssembly for its runtime.
  [#187](https://github.com/notlibrary/USSR/pull/187)–[#191](https://github.com/notlibrary/USSR/pull/191) · [#200](https://github.com/notlibrary/USSR/pull/200) · [#216](https://github.com/notlibrary/USSR/pull/216)–[#223](https://github.com/notlibrary/USSR/pull/223) · [#227](https://github.com/notlibrary/USSR/pull/227) · [#231](https://github.com/notlibrary/USSR/pull/231)
- Kazan downloads files to `~/Downloads` and shows filename, progress,
  speed, and status in a session window. Ctrl+H opens persistent
  browsing history stored in Dubna KV. The address bar supports
  selection, cut and copy, and Backspace repeat.
  [#199](https://github.com/notlibrary/USSR/pull/199) · [#228](https://github.com/notlibrary/USSR/pull/228) · [#229](https://github.com/notlibrary/USSR/pull/229)
- Tatarstan adds a plain-text mail client with account and folder navigation,
  a threaded message list, a reading pane, and separate composition and
  account windows. Moscow ships five graphical apps with Kremlin launchers.
  [#192](https://github.com/notlibrary/USSR/pull/192) · [#193](https://github.com/notlibrary/USSR/pull/193)
- Siberia adds AutoSum, ascending and descending column sorts, bold and
  italic cell text, and fill and text colors with an RGB picker. Toolbar
  icons have a fallback for older Petersburg runtimes.
  [#213](https://github.com/notlibrary/USSR/pull/213)–[#215](https://github.com/notlibrary/USSR/pull/215)
- Tula adds a text-label dialog, Cyrillic input and a placement preview.
  Moscow restores the crosshair and reduces pointer redraws. Sochi adds
  a score sheet.
  [#182](https://github.com/notlibrary/USSR/pull/182) · [#186](https://github.com/notlibrary/USSR/pull/186) · [#230](https://github.com/notlibrary/USSR/pull/230)
- Tula, Siberia and Novosibirsk offer to save, quit or cancel when changes
  are unsaved. Mbl rejects a normal quit in that case and accepts `q!`.
  Kremlin opens text files in Novosibirsk and stabilizes its Start menu
  redraw and hover tracking. Kazan and Novosibirsk use DejaVu Sans Mono on
  Moscow.
  [#196](https://github.com/notlibrary/USSR/pull/196)–[#198](https://github.com/notlibrary/USSR/pull/198) · [#212](https://github.com/notlibrary/USSR/pull/212)

### Language and tools

- The USSR command line adds `ussr --link script.su` to combine `.ru`
  modules into a single bytecode program with a selected entry point
  and output filename.
  [#225](https://github.com/notlibrary/USSR/pull/225)
- Ver adds distributed version control with branches, commits, diffs, and
  HTTP peers, storing repository data in Dubna KV. Its Git compatibility
  layer supports clone, add, commit, push, and pull against Git repositories
  over Smart HTTP(S).
  [#232](https://github.com/notlibrary/USSR/pull/232) · [#233](https://github.com/notlibrary/USSR/pull/233)
- China adds a `make` command written in USSR, with `Makefile` and `all`
  as defaults, and `cal` to show the current month in the console.
  [#224](https://github.com/notlibrary/USSR/pull/224) · [#234](https://github.com/notlibrary/USSR/pull/234)
- Lenin discovers OpenRouter models for experiments and ships as
  `lenin.ru` on the Moscow live ISO, callable through `lenin(_):`.
  [#183](https://github.com/notlibrary/USSR/pull/183) · [#184](https://github.com/notlibrary/USSR/pull/184) · [#203](https://github.com/notlibrary/USSR/pull/203)
- Moscow CI installs CMake for the native daemon builds. Kazan includes
  a Windows build command and regression coverage for HTML, CSS,
  JavaScript-to-WebAssembly, and modern-page rendering.
  [#191](https://github.com/notlibrary/USSR/pull/191) · [#211](https://github.com/notlibrary/USSR/pull/211) · [#231](https://github.com/notlibrary/USSR/pull/231)


## [0.5.1] - 2026-12-01

### Added

- Moscow boots with a five-second ASCII splash on UEFI and legacy BIOS. Space
  opens a menu to continue, start single-user mode, reboot, or enter the
  bootloader prompt. The prompt can change the timeout or artwork for the
  current boot. Single-user mode keeps the usual login and skips automatic
  Kremlin startup. [#179](https://github.com/notlibrary/USSR/pull/179)
- Moscow supports xHCI USB keyboards and mice under UEFI, including wheel
  scrolling and middle-click. The boot console reports USB input detection.
  [#162](https://github.com/notlibrary/USSR/pull/162) · [#164](https://github.com/notlibrary/USSR/pull/164) · [#165](https://github.com/notlibrary/USSR/pull/165)
- Moscow adds `re0` for supported RTL8111H/RTL8168H-family Gigabit Ethernet
  controllers. The driver uses the existing DHCP and IPv4 stack and keeps
  Intel e1000 as a fallback. Verified on an ASUS B450 motherboard. [#178](https://github.com/notlibrary/USSR/pull/178)
- Moscow supports console accounts in `/etc/passwd`. The `ted` master-admin
  role can register users with `reguser`. New accounts get a private
  `/home/<username>` directory. The live system starts as `ted`.
  [#171](https://github.com/notlibrary/USSR/pull/171) · [#172](https://github.com/notlibrary/USSR/pull/172)
- Belarus stores file owners and octal permission modes. China adds
  `chmod`, including recursive `-R`, and `chown`.
  [#172](https://github.com/notlibrary/USSR/pull/172)
- China ships precompiled utilities for file operations, text inspection,
  paging, process and filesystem information, accounts, and system information.
  They include `head`, `tail`, `less`, `grep`, `ps`, `mount`, and `uptime`
  and run directly from Rush on the live ISO and installed systems.
  [#170](https://github.com/notlibrary/USSR/pull/170)
- Kaliningrad opens interactive SSH sessions on Linux and Windows through
  OpenSSH. Its Moscow backend supports password authentication with a pinned
  server host-key fingerprint. [#175](https://github.com/notlibrary/USSR/pull/175)
- Kremlin supports keyboard navigation in the desktop panel. Tab moves focus,
  Enter opens the focused item, and Ctrl+Esc opens the Kremlin menu.
  [#166](https://github.com/notlibrary/USSR/pull/166)
- Tula adds a selection tool, layers, blocks, line types and weights, snapping,
  circle segments, and splines. The Text, Linear Dimension, and Diameter
  Dimension tools have toolbar icons and use Pobeda drafting lettering. DXF
  exports retain the visible dimension arrows and labels.
  [#121](https://github.com/notlibrary/USSR/pull/121) · [#140](https://github.com/notlibrary/USSR/pull/140) · [#145](https://github.com/notlibrary/USSR/pull/145) · [#176](https://github.com/notlibrary/USSR/pull/176)
- Petersburg adds Open and Save dialogs, recent files, toolbar menus, icon
  buttons, and rearrangeable toolbars. Dialogs support arrow-key navigation
  and double-click. Siberia, Novosibirsk, and Tula gain scrollbars.
  [#136](https://github.com/notlibrary/USSR/pull/136) · [#137](https://github.com/notlibrary/USSR/pull/137) · [#144](https://github.com/notlibrary/USSR/pull/144)
- Siberia gains multiple sheets, drag selection, more spreadsheet functions,
  and OpenDocument Spreadsheet (`.ods`) import and export. Novosibirsk adds
  formatting, undo, and HTML, Markdown, and RTF support. Tver adds drive
  selectors, F1 help, a viewer, ZIP browsing, and trash.
  [#120](https://github.com/notlibrary/USSR/pull/120) · [#122](https://github.com/notlibrary/USSR/pull/122) · [#123](https://github.com/notlibrary/USSR/pull/123) · [#139](https://github.com/notlibrary/USSR/pull/139) · [#142](https://github.com/notlibrary/USSR/pull/142) · [#143](https://github.com/notlibrary/USSR/pull/143)
- Mbl gains editor motions, operators, search, ex commands, and macros.
  Mbltishi adds a VT emulator model and headless mode. Klin adds calculator
  memory, ANS, and configurable word sizes.
  [#111](https://github.com/notlibrary/USSR/pull/111) · [#112](https://github.com/notlibrary/USSR/pull/112) · [#115](https://github.com/notlibrary/USSR/pull/115)
- Sochi adds a graphical table with bots and LAN host/join modes, plus saved
  games, hand analysis, and CSV export. KGB adds a query engine and a knowledge
  base for all 118 chemical elements.
  [#113](https://github.com/notlibrary/USSR/pull/113) · [#129](https://github.com/notlibrary/USSR/pull/129) · [#131](https://github.com/notlibrary/USSR/pull/131) · [#132](https://github.com/notlibrary/USSR/pull/132) · [#138](https://github.com/notlibrary/USSR/pull/138)
- Ural adds version constraints, package validation, dependency inspection,
  and package execution commands. Stalin adds verification, backup and
  restore, conversions, and FAT32 tools. Belarus adds symlinks, host-tree
  operations, and inspection and repair tools.
  [#124](https://github.com/notlibrary/USSR/pull/124) · [#125](https://github.com/notlibrary/USSR/pull/125) · [#127](https://github.com/notlibrary/USSR/pull/127)
- The standard libraries gain text, encoding, path, date, JSON, and argument
  helpers. Ryazan adds script HTTP, WebSocket, and SMTP tools. Omsk expands
  its image formats and operations. Ukraine adds HTTP keep-alive and
  framework helpers. Novgorod adds moderation, an API, and feeds. Dubna
  adds prepared statements, typed rows, `COPY`, and `NOTIFY`.
  [#105](https://github.com/notlibrary/USSR/pull/105) · [#106](https://github.com/notlibrary/USSR/pull/106) · [#107](https://github.com/notlibrary/USSR/pull/107) · [#108](https://github.com/notlibrary/USSR/pull/108) · [#109](https://github.com/notlibrary/USSR/pull/109) · [#110](https://github.com/notlibrary/USSR/pull/110)
- Murmansk adds firewall lists, sets, limits, schedules, and profiles. USA
  adds `_Generic`, `typeof`, `__COUNTER__`, GCC bit builtins, and warning
  controls. Lenin adds beam search, mutation and crossover, weighted
  criteria, cost tracking, and resume.
  [#116](https://github.com/notlibrary/USSR/pull/116) · [#118](https://github.com/notlibrary/USSR/pull/118) · [#128](https://github.com/notlibrary/USSR/pull/128)

### Changed

- Moscow now starts Rush (`rush`) as its default shell with the familiar
  `russia>` prompt and command syntax. Rush resolves installed programs by
  name and sends bytecode to the NASM runtime. Russia remains available
  for source compilation and compatibility.
  [#169](https://github.com/notlibrary/USSR/pull/169) · [#170](https://github.com/notlibrary/USSR/pull/170)
- Moscow creates the first master administrator during setup on the first
  boot from the installed disk, after installation completes.
  [#173](https://github.com/notlibrary/USSR/pull/173)
- Petersburg redraws windows when they change. Tula caches object snapping
  and redraws only the crosshair on ordinary pointer movement. Mbl and
  Novosibirsk handle large files faster, and large heaps avoid quadratic
  garbage-collection work.
  [#134](https://github.com/notlibrary/USSR/pull/134) · [#135](https://github.com/notlibrary/USSR/pull/135) · [#141](https://github.com/notlibrary/USSR/pull/141)
- Kremlin adds trash, clipboard and undo operations, file associations, and
  launcher shortcuts. The documentation gains generated references, a link
  checker, and a Moscow Software Distribution license document.
  [#117](https://github.com/notlibrary/USSR/pull/117) · [#130](https://github.com/notlibrary/USSR/pull/130) · [License commit](https://github.com/notlibrary/USSR/commit/5109b1241696c122cd36a5c4e2b55dccef6fd3d5)

### Fixed

- Moscow copies installation data in bounded chunks, reducing memory use on
  low-RAM machines. Kremlin startup now runs through Rush from the installed
  system, and boot checkpoints help diagnose firmware handoff and input
  failures. [#163](https://github.com/notlibrary/USSR/pull/163) · [#164](https://github.com/notlibrary/USSR/pull/164)
- Moscow improves the BIOS USB boot path and the UEFI handoff on systems
  without a serial port. The UEFI loader handles EFI filesystem images and
  uses a low-memory runtime handoff. [#162](https://github.com/notlibrary/USSR/pull/162)
- Mbl runs in the Moscow console and inside Kremlin’s Mbltishi terminal,
  with its editor commands available on both paths.
  [#167](https://github.com/notlibrary/USSR/pull/167)
- Tula starts on Moscow using the NASM runtime, avoiding the compiler
  fallback that overflowed the VM stack. Its label field is visible above
  the canvas, and Petersburg textboxes accept Unicode and delete whole
  characters on Backspace.
  [#176](https://github.com/notlibrary/USSR/pull/176) · [#177](https://github.com/notlibrary/USSR/pull/177)
- Belarus and KGB tests use deterministic random seeds, and Belarus
  `stat` expectations cover the new permission and owner fields.
  [#114](https://github.com/notlibrary/USSR/pull/114) · [#126](https://github.com/notlibrary/USSR/pull/126) · [#174](https://github.com/notlibrary/USSR/pull/174)

## [0.5.0] - 2026-11-16

### Added
- `src/moscow/bochsrc.bxrc`: Moscow in Bochs 3.1, double-clicked or run from
  `src/moscow`: the install disk with the ISO in the CD drive, COM1 to a file; it
  boots, runs Kremlin and powers off by ACPI.
- UEFI boot for Moscow: `BOOTX64.EFI` (`src/moscow/efi/loader.c`), a UEFI loader
  that finds the Moscow image through the firmware, loads the boot files from
  1 MiB up and, from a CD, the whole image as a RAM disk (`/dev/ram`, the root),
  and hands over the GOP framebuffer, ACPI's RSDP and the memory map. The ISO has
  it as a second El Torito entry, an EFI system partition image made by
  `tools/mkesp.su` (FAT12, in USSR). With no VGA text mode under UEFI, the
  console draws on the framebuffer (`fbcon.inc`) in an 8x16 font made from Pobeda,
  scaled to the screen; Kremlin runs and gives the screen back. Tried with QEMU's
  OVMF and VirtualBox's EFI. `moscow.mk` builds the loader when clang and
  lld-link are there.
- ACPI and the APIC in Moscow. `acpi.inc` finds the ACPI tables (RSDP, RSDT or
  XSDT, FADT, MADT) and powers the machine off by S5, its sleep type read from
  the DSDT's `\_S5_`: `halt(_)` and Ctrl-D now switch off VirtualBox and real
  machines, not only QEMU. `apic.inc` gives the 100 Hz tick from the local
  APIC's timer, counted against the PIT at boot, with the 8259 PICs masked and
  the MADT's IOAPICs set up masked; without an APIC the PIT stays. The boot
  prints an `acpi:` line, and `k_acpi(v)` gives what was found.
- SATA disks in Moscow: an AHCI driver (`src/moscow/arch/amd64/ahci.inc`) gives
  the disks on the first AHCI controller as `/dev/sda` .. `/dev/sdh` (DMA,
  LBA48) next to the IDE ones, for `bread`, `bwrite`, `bdevices`, the root file
  system and the installer, which writes VirtualBox's disks (VBOX) as it does
  QEMU's. The boot loader reads the boot files of a hard disk through the BIOS
  now, so a disk on SATA (or anything the BIOS boots from) starts Moscow. In
  VirtualBox: install from the ISO onto a SATA disk, then boot from it.
  `qemu_test.py` installs onto a disk on QEMU's AHCI controller and boots it
  (`--no-sata` skips it).
- `build_glfw.bat`, the Windows GUI build (`ussr.exe` with Petersburg on GLFW):
  it stops early when the parser and lexer are not generated or `ussr.exe` is in
  use, instead of failing later in the compiler or the linker.
- Alt+Tab in Moscow's GUI: held Alt and Tab go through the windows of every
  program (and Kremlin's desktop) in a list of their titles; letting Alt go
  brings the one chosen to the top with the keys.
- `research/neuroslop_enrichment_and_refining.md`: the two operations, a model of
  them and a proof of the enrichment window in it (`research/window.py` has the
  numbers). From it, Lenin gets `--method funnel` (wide, then deep), a critic
  that is not the author, a note in the report when the winner may be fitted to
  the test, and the tests' leak in `--stats`.
- Lenin in Moscow: `/bin/ussr` links OpenSSL, so `prompt` and `tls_*` reach
  HTTPS from the kernel, and Moscow's Linux programs can start others the way
  musl's `posix_spawn` does (`clone` with `CLONE_VM | CLONE_VFORK`, `execve`,
  `wait4`; no `fork`). `ussr` starts programs with `posix_spawn` everywhere, and
  `USSR_EXTERNAL_OUTPUT` sends an external command's output to a file. With no
  shell Lenin runs each test as a program and its arguments (`--direct`).
- Moscow picks one of its three runtimes for a program: a `.ru` runs on the NASM
  runtime, and so does a `.su`, compiled by `/bin/ussr -c`, from the russia shell
  too; russia.ru interprets a `.su` on a disk without `/bin/ussr`, or one that
  calls a command the NASM runtime does not have (`async`: the runtime's new
  `k_ru_check` and `k_ru_missing` tell before it runs), and
  `run(_): "ussr" "a.su"` runs on the native ussr. `runtime(r): name` says which.
- Lenin, from `research/refine_and_enrich.md`: a hidden test (`--holdout`) whose
  output no model sees; `--patience`, `--target` and `--budget` to stop a run; the
  handoff to the next model carries the requirements so far and the known
  defects of other answers; and when enrich stalls on a failing best it refines
  the prompt again. The docs say plainly that enrichment is not voting.
- Lenin refines and enriches as `research/README.md` defines them. Refining:
  `--task` adds sub-tasks to the prompt, and `--refine N` refines in rounds of a
  draft, its test and what it shows is missing, until a round finds nothing new.
  Enrichment: `--score` ranks answers by how much of a test suite they pass, and
  `--method enrich` passes the best on until a cycle finds nothing better.
- Runtime errors say where: `file:line: runtime error: what`, then the calls they
  were in. A mistyped command gets `did you mean`, a null operand is named, and
  concat says which types it got. A failure caught by `try` reports no location.
  `.ru` files have no source lines yet (`ip N:`), and `russia.su` reports errors in
  the scripts it runs as before, with no lines. On Windows a missing command now says `command not found`.
- Lenin keeps a record: every run adds to `~/.lenin/history.tsv`, and `--stats`
  reports pass rates and wins by model, and how often later cycles win or a
  baseline is beaten.
- Lenin's `--method chain`: the centrifuges work one after another, and each gets
  the current best answer, what the one before it did included. Each model's prompt
  is now written next to its answer.
- `USSRmajorminorpatch.ISO`, the eighth release artifact: the install disk's files
  in ISO 9660 with Joliet long names, for reading on any system. It boots: El
  Torito, an ATAPI driver in the loader and the kernel, and the system runs from
  the disk image on the CD, what it writes kept in memory. `install(_):` works from it.
- Regular expressions: `re_test`, `re_find`, `re_pos`, `re_all`, `re_replace` and
  `re_split`, builtin in `ussr`, in `russia.su` and in Moscow's runtime. UTF-8
  aware, with groups, lazy repeats and the `i`, `m` and `s` flags. They run in
  linear time on a Pike VM, so no pattern can hang them; there are no
  backreferences and no lookaround.
- Lenin (`src/lenin`), the agent that enriches and refines neuroslop code: it
  refines a prompt, gives it to several models for a number of cycles, measures
  every answer with your test (size, speed), extracts the best and reports, with
  a baseline to compare against if you have one. Without a test the models vote
  blind and the report says nothing was run. Keys stay in environment variables.
- Moscow runs Linux programs: a static PIE x86-64 ELF program runs unchanged
  in ring 3, and the kernel answers its system calls (memory, time, files,
  directories, the console). `build.sh` builds `ussr` against musl into
  `/bin/ussr`, so `run(st): "ussr" "script.su"`, `ussr -c` and its REPL work
  on Moscow. The timer preempts these programs, `limit` and `fg` apply, and
  an exception ends the program (139), not the machine.
- Ural runs on Moscow: `/bin/ural` is the same C with SQLite, curl, OpenSSL and
  zlib linked in, and packs, searches, installs and uninstalls packages over
  verified HTTPS. For it, Linux programs gain TCP and UDP sockets, name lookups
  (`/etc/hosts`, `/etc/resolv.conf`), `poll`, pipes, `pread` and `pwrite`; the
  disk gains Mozilla's root certificates in `/etc/ssl/certs.pem`.

### Changed
- `ussr-ubuntu.mk` records the compiler, its version and the flags in
  `src/.build-flags`, and every object depends on it: changing compilers,
  `DEBUG=1`, GLFW or OpenSSL rebuilds them all, where a leftover object built
  the other way (a non-PIE `bestline.o`) used to break the link.
- The Moscow disks are built by `moscow.mk` at the root (`make -f moscow.mk`),
  which replaces `src/moscow/build.sh`: what was fetched and built from it
  stays, and a second make redoes only what changed (the disk and the ISO are
  made again each time). A piece that cannot be built is left off with a note,
  as before; `STRICT=1`, which the release and Run All workflows use, makes it
  an error instead of their checks after the fact. On Windows it runs in WSL.

### Fixed
- Moscow's windows needed QEMU's standard VGA (PCI 1234:1111); in VirtualBox
  Kremlin found "no screen for windows" and then stopped on "invalid operand
  types". The GUI now takes any PCI display adapter whose Bochs VBE registers
  answer, with the framebuffer at its first memory BAR: VirtualBox's VMSVGA,
  VBoxSVGA and VBoxVGA all run Kremlin. And `createwindow` stops a program
  that gets no window with "no window for this program", where it used to go
  on with null.
- Moscow stopped with "CPU exception 13" in VirtualBox (and on AMD hardware,
  or QEMU with KVM or WHPX on it) at the first Linux program, as when
  `run(_): "kremlin"` compiles Kremlin with `/bin/ussr`: AMD's `SYSRET` takes
  ring 3's SS from STAR as it is, without the RPL of 3 Intel's adds, so the
  program ran with SS 0x18 and the next `iretq` back to it was refused. STAR
  holds 0x13 now, as Linux's does. QEMU's own CPU never checked, so the tests
  did not see it. A CPU exception's report now always reaches the serial port.
- No ISO could be made with the xorriso of Ubuntu's runners (1.5.6): libisofs
  cannot write the El Torito boot information table for a boot file as big as
  the 64 MiB install disk. `src/moscow/tools/boot_info.sh` writes it after
  `xorriso`, and the ISO boots and installs as before.
- zlib 1.3.2 for Moscow's `/bin/ural` came from a URL zlib.net no longer
  serves (only its latest release is at the top); it comes from zlib.net's
  `fossils/` archive now, the same file by its SHA-256.
- Moscow's `/bin/ural` did not build: musl is built without its dynamic
  loader, so curl's `configure` could not run the programs it links; they are
  linked `-static` now. musl's `musl-gcc` wrapper is asked for
  (`--enable-wrapper=gcc`) instead of left to configure, which skips it on
  some hosts.
- Klin opened in Moscow and was gone at once: since `.su` programs run
  compiled on the NASM runtime, Petersburg's `run(_):` there only returned,
  `init` ended and its window with it. A program that calls it now runs
  through russia.ru, which delivers its events (`k_ru_check` counts
  `petersburg_run` as russia.ru's).
- With two Petersburg programs open in Moscow, each one's taking of its events
  threw the other's away: with Klin open, Kremlin's panel stopped answering
  clicks. A program now takes only its own; the others' wait for them.
- Kremlin's pointer drifted from the host's after it left QEMU's window and
  came back: the PS/2 mouse only says how far it moved. The GUI now takes
  QEMU's vmmouse, which says where the pointer is, and keeps the PS/2 mouse
  where there is none.
- Nothing typed in QEMU's window reached Kremlin or Mbltishi when Kremlin was
  started from the keyboard: the GUI read the PS/2 controller's command byte
  without emptying it first, took the release of that Enter for it, and wrote
  it back with the keyboard's clock off. It now empties the controller first
  and turns the keyboard on (with set 1 translation) whatever it read.
- A click on Kremlin's desktop raised it over every window, so Mbltishi was
  hidden and the keys typed for it went to Kremlin. The desktop now takes the
  focus but stays at the bottom; a click in a window gives that window the keys
  back.
- Linux programs on Moscow got nothing when they read a file with a zero byte
  in it, and `fstat` gave a different inode from `stat`.
- Moscow kept a program run's sockets and TLS credentials after it ended: the
  test of their owner divided with `/`, which gives a real. A killed Novgorod's
  port can be listened on again; `qemu_test.py` now checks that.

## [0.4.9] - 2026-11-04

The second wave of the project is finished: every subproject listed in
the README has code, and with usa, the C compiler, USSR is complete.

### Added
- Moscow's memory and tasks. Physical memory is 4 KiB page frames; every
  address space has page tables of its own over the shared identity map,
  its private half paged on demand by the page fault handler. Heaps are
  TLSF (Two-Level Segregated Fit): the kernel's, and one per program run
  in a 16 GiB window, every page given back when the program ends.
  `spawn(id): program [args ...]` runs a program as a task of its own,
  `tasks(_):`, `kill(r): id`, `wait(status): id`: each task has its own
  stack, address space, kernel variables and runtime state; the timer
  switches tasks every 10 ms at a VM instruction outside kernel
  commands, and waits (sleep, console input, a task's end) are kept as
  russia's and ussr's kqueue-like event queue keep them.
- Kernel commands are system calls: arguments copied into the kernel's
  value heap (shared by every address space, demand paged), results
  copied out into the caller's; a mark-and-sweep collector frees the
  value heap (roots: the kernel's variables and the VM areas of the
  commands every task is in). One kernel state serves every task: the
  shell pings while Novgorod serves from a task, Kremlin launches
  Mbltishi and Tver as tasks and goes on, and every task has a console
  of its own. Sockets, windows and TLS credentials belong to the
  program run that made them and go when it ends, or when its task ends
  or is killed. `qemu_test.py` checks switching, waiting, kill, memory
  given back, the shared network and the collector.
- Moscow's console, priorities, limits and ring 3. `fg(status): id`
  gives a task the console (Ctrl-C ends it, Ctrl-Z gives it back with
  the task in the background); `prio(old): id n` gives a task a slice
  of n ticks; `limit(old): id kib` ends a task that goes over that much
  memory of its own. C code a program loads runs in ring 3 with a TSS
  and ring 3 segments: it can use only its task's private pages, and
  what reaches beyond them (the kernel's memory, `cli`, I/O) stops the
  call, not the kernel.
- Windows in Moscow: Petersburg (`src/petersburg.c`, unchanged) built
  into `/lib/gui.so` with a small C library, OpenGL 1.1 in software
  and a GLFW of its own on the Bochs/QEMU VGA framebuffer (32-bit,
  1024x768, 1536x1024 or 1920x1080) with the PS/2 keyboard and mouse:
  windows with title bars, dragged and closed. `src/moscow/gui.su`
  makes every `petersburg_*` native a kernel command, so Kremlin, Tver
  and other Petersburg programs run from their source; windows belong
  to the program that made them; text mode comes back with the last
  one. `/etc/gui.conf`; an installed system boots into Kremlin (a key in
  the first 3 seconds gives the shell). `qemu_test.py` drives Kremlin,
  Mbltishi and Tver with QEMU's mouse and keyboard.
- Mbltishi (`src/Mbltishi`), the desktop's terminal: the USSR shell in
  a window, on Moscow's terminal (`terminal_open`, `terminal_run`; the
  runtime's `k_console` hooks the console to C functions), Pobeda
  glyphs and the console's ANSI sequences. Kremlin's Terminal pin starts
  it on Moscow.
- Moscow: `launch`, `cd`/`getcwd`, `copy_file`, `remove_dir`; `is_dir`
  and `list_dir` answer as the hosted ussr does (1/0, folders with a
  trailing `/`); `OS=Moscow`, `HOME` and `USSR_HOME` are set at boot;
  a bare `run(_): "russia"` is the shell from `/boot`.
- Moscow's DHCP client in a file of its own (`src/moscow/dhcp.su`) that
  keeps the lease: renews at T1, rebinds at T2, starts again on a NAK or
  when the lease ends, sends its host name, and releases. `dhcp(_):`
  shows the lease, `dhcp(_): "renew"` and `dhcp(_): "release"`.
- TLS in Moscow: Ryazan's `tls_*` commands in the kernel
  (`src/moscow/tls.su`) over BearSSL 0.6, which `build.sh` fetches (its
  SHA-256 checked) and compiles freestanding with `src/moscow/lib/tls.c`
  into `/lib/tls.so`, loaded at boot through the ELF loader. Novgorod
  serves HTTPS in Moscow and Moscow is a TLS client (Ryazan), both
  checked by `qemu_test.py`; PEM credentials and trust anchors.
- Moscow's TCP carries any bytes: its buffers are byte vectors, kept
  with the runtime's `k_bytes_append`, `k_bytes_cut` and `k_bytes_drop`.
- C libraries as USSR commands: `c_load`, `c_sym`, `c_call` (up to 12
  integer, string or byte-buffer arguments), `c_alloc`, `c_free`,
  `c_read`, `c_write`, `c_string`. The hosted ussr loads `.dll`/`.so`
  with LoadLibrary/dlopen (`src/cffi.c`); Moscow's runtime has an ELF
  loader for freestanding shared objects (`arch/amd64/cffi.inc`:
  relocations, imports from a small C runtime, constructors), and
  `build.sh` builds `src/moscow/lib/*.c` into `/lib`. russia.su passes
  up to sixteen arguments to host commands.
- Murmansk (`src/murmansk`), the firewall of Moscow's network stack:
  ordered `allow`/`deny` rules by direction, protocol, port range and
  network, a policy for each direction, stateful (connections, ping and
  DHCP answers pass), silent drops counted and logged. Rules come from
  `/etc/murmansk.rules` at boot (the install disk opens ping and ports
  8080 and 8443); `fw(_):` lists, adds, deletes and saves them.
- Dubna KV (`src/dubna/kv.su`): a key-value store in one file in the
  manner of LMDB, a copy-on-write B+ tree of 4096-byte pages behind two
  meta pages, kept in memory in `btree` containers; `dubna_kv_open`,
  `get`, `put`, `del`, `range`, `count`, `commit`, `abort`. A crash or a
  torn meta page loses at most the commit being written; freed pages
  come back two commits later. `novgorod --kvdb FILE` keeps the posts
  in one, on a host and in Moscow.
- Belarus reads and writes inside a file (`bl_pread`, `bl_pwrite`), and
  Moscow's `bread`, `bwrite` and `bsize` reach files of the root file
  system that way, as ussr does with host files.
- Moscow has a network: an e1000 driver in the runtime (found on PCI,
  polled; `net_info`, `net_recv`, `net_send`, `net_sum`) and a TCP/IP
  stack in USSR, `src/moscow/net.su`: Ethernet, ARP, IPv4, ICMP echo,
  a DHCP client and TCP (handshakes both ways, windows,
  retransmission, FIN and RST). The kernel gives programs ussr's socket
  commands (`socket_tcp` ... `socket_connect`, `wait_readable`) on it,
  and `net(_):` and `ping(_):`. Novgorod runs in Moscow from its source
  and serves its pages and takes posts over HTTP; `qemu_test.py` checks
  it through a forwarded port, and the post after a reboot.
- Moscow has `rename_path` (Belarus `bl_rename`: a rename moves the
  entry, never onto an existing name) and `localtime`.
- russia.su passes up to twelve arguments to host commands (six
  before), and `wait_readable` and `wait_writable` let its other tasks
  run, as ussr's scheduler does.
- Moscow's console is a terminal. `terminal_raw` switches it to raw
  mode: `terminal_getch` returns each byte unechoed, the keyboard's
  arrows, Home, End, Insert, Delete and Page keys come as ANSI
  sequences, Ctrl with a letter as its control code;
  `terminal_key_ready` and `terminal_escape` are there, and
  `terminal_size` answers `"25 80"` as ussr does. The VGA screen carries
  out ANSI escapes (cursor positioning and moves, erase in display and
  line, SGR reverse, bold and colours) and puts a UTF-8 character in one
  cell. The shell reads lines in raw mode now: Up and Down walk its
  history, kept in `/.ussr_history`.
- Moscow files by handle: `open_file`, `read_line`, `read_file`,
  `write_file` and `close_file` work on the Belarus root as in ussr.
- `run` in Moscow starts `.su` programs from their source through
  russia.ru and finds a bare name as `/bin/name.ru`, `/bin/name.su` or
  the project's `src/name/name.su`: `run(_): "Mbl" "/home/notes.txt"`
  edits a file with the Mbl editor, unchanged, and the note is there
  after a halt and the next boot (checked by `qemu_test.py` through the
  serial line and the VGA text memory).
- The `btree` container: `btree(t):` makes an ordered map kept in a B+
  tree (`src/btree.c`), keys numbers or strings, values anything;
  `btput`, `btget`, `bthas`, `btdel`, `btlen`, `btfirst`, `btlast`,
  `btfloor`, `btceil`, `btprev`, `btnext`, `btrange` and `btkeys` work on
  it, `len` and `typeof` know it, `encode` writes its `[key, value]`
  pairs and the collector finds trees only cycles keep. `bcopy(n): src
  slba dst dlba count [sector]` copies sectors between disks or images.
- Belarus (`src/belarus`), the USSR file system: one B+ tree of paths
  whose nodes are blocks of UNO text behind an ASCII header with a
  CRC-32, file data in extents of 4 KiB blocks. A library and a command
  line (`mkfs`, `ls`, `tree`, `cat`, `put`, `putlist`, `get`, `write`,
  `mkdir`, `rm`, `fsck`, `info`) on whole disks, images and MBR or GPT
  partitions. Stalin knows the partition type `belarus` and shows the
  file system and its label.
- Moscow boots from a Belarus disk: `build.sh` makes `ussr.img`, the
  install disk, with the boot image in its first 4 MiB and a Belarus
  partition holding `/bin` (install, stalin, belarus), `/boot`, `/etc`
  and the whole project in `/src/ussr`. The runtime has an ATA driver
  under ussr's block commands (`/dev/hda` .. `/dev/hdd`), the btree
  container, `sha256`, `clear_bytes`, `DECODE_UNO`, `k_exec_bytes` and
  `k_syscall`, with which the kernel takes over `ls`, `cat`, `readfile`,
  `writefile`, `file_exists`, `run`, `df`, `fsck` and the other file
  commands and serves them from its root file system.
- The installer (`src/moscow/install.su`), a USSR script: `install(_):`
  in the Moscow shell asks which disk, how to partition it (a new MBR or
  GPT table, or the free space), the size, label, host name and how much
  to copy, makes the partition with Stalin and the file system with
  Belarus, copies the system or the whole project and the boot loader,
  and the disk boots on its own. It writes only to virtual disks (QEMU
  disks in Moscow, image files under ussr). `tools/qemu_test.py` installs
  onto a qcow2 disk and boots it.
- Moscow (`src/moscow`), the amd64 kernel: a two-stage NASM boot loader
  (`arch/amd64/boot.nasm`) enters long mode and starts the NASM USSR
  runtime (`arch/amd64/ussr_rt.nasm`), a `.ru` bytecode VM on bare metal
  with VGA, serial, keyboard and timer services (`k_*`). It runs the
  kernel `moscow.ru`, which runs the shell `russia.ru`: the self-hosted
  interpreter `src/russia/russia.su`, whose REPL is the shell. Commands
  russia.su does not know go to the runtime through its host calls, so
  `uptime(_):`, `ls(_):`, `mem(m):`, `run(s): "f.ru"` and the rest are
  USSR commands. Stage 2 enters long mode at once and loads the files
  from 1 MiB up with its own ATA driver; the runtime has its own GDT,
  maps all RAM and puts the heap in the largest region. `image.nasm`
  makes the boot disk and `tools/qemu_test.py` drives the shell in QEMU.
- Omsk (`src/omsk/omsk.su`), image thumbnails in pure USSR: PNG (every
  colour type and depth) and sequential JPEG in, a baseline JPEG fitted
  into a square box out. The RUND stack becomes the ROUND stack: Ryazan,
  Omsk, Ukraine, Novgorod, Dubna.
- usa (`src/usa/usa.su`), a C compiler written in USSR: C99 in, `.ru`
  bytecode out. A preprocessor forked from russia's `pp.su` with `#`
  directives (`#if` expressions, `#`/`##`, variadic macros), a
  hand-written lexer and recursive-descent parser, a code generator for
  the VM, a linker and the `.ru` writer, and a C library written in C
  (stdio, printf/scanf with exact doubles, stdlib, string, math, time,
  getopt). Builds pikchr (its 102 tests render as with gcc), lemon (it
  regenerates pikchr's parser byte for byte), tpm (its test battery
  passes), prng_xrp and LINPACK.
- Sochi, three-player Preferans over UDP with LAN discovery and chat, on
  new `socket_udp`, `socket_sendto`, `socket_recvfrom` and
  `terminal_key_ready` builtins.
- Stalin, the GPT/MBR partition editor, on the block I/O builtins.
- KGB, the Knowledge Giga Base; Siberia, the office package (spreadsheet
  and `--pad` document editor).
- The RUND stack: Ryazan (TLS for ukraine and `prompt`), Novgorod (the
  image forum, with `--prefix` and a deploy kit) and Dubna (the
  PostgreSQL client).
- Kremlin, the full-screen desktop, and Klin, the calculator.
- `launch` and `localtime` builtins, Petersburg full screen, double-click
  and menu events, scaled text; hex integer literals (`0xCAFEBABE 0xDEADBEEF`).

### Changed
- Belarus is format 2: the B+ trees map blocks of files to the disk.
  Every file and directory has an inode whose block map, a B+ tree from
  the index of a block of the file to its LBA, starts in the inode and
  grows out of it into nodes of its own; reads and writes find blocks
  through it and read along its linked leaves a run at a time. A
  directory is a file of `[name, inode]` pairs. Removing a file gives
  its data, map nodes and inode back; `fsck` checks every map against
  the file's size. Format 1 disks are refused: make them again.
- The install disk takes no build products from the tree: object files,
  binaries, `.ural` packages and disk images stay out of `/src/ussr`
  (when the files do not come from `git ls-files`).
- Belarus paths take `.` and `..`: `/src/Mbl/../libs` is `/src/libs`.
- The startup file `moscow.su` is now `kiev.su`, and `USSR_MOSCOW` is
  `USSR_KIEV`: Moscow is the name of the amd64 kernel. Rename a personal
  `~/moscow.su` to `~/kiev.su`; the old names are no longer read.
- Siberia is split in two: `src/siberia/siberia.su` is the spreadsheet
  and the document editor (`siberia.su --pad` before) is Novosibirsk,
  `src/novosibirsk/novosibirsk.su`, which includes Siberia for the shared
  parts. The pad's engine checks moved to `tests/novosibirsk_test.su`.
- Novgorod makes its 200x200 thumbnails on the server with Omsk, into
  `thumbs/`, and takes the image size from the picture itself; the footer
  links the ROUND stack to the USSR repository.
- `tests/run_all.sh` no longer runs the Stalin test (it writes partition
  tables) or usa's (usa is tested its own way).
- `src/Makefile.am` ships every file of every `.su` package in `make
  dist` (Novgorod's deploy kit, Ukraine, Dubna, Omsk, Sochi and usa were
  missing or only their `box.uno`); `Makefile.msc` and `ussr-ubuntu.mk`
  list every header each object includes, so editing one rebuilds them.
- The optimization cycle (docs/OPTIMIZATIONS.md): getf/at/setf/len fast
  paths, the integer fast path, shared reference-counted strings, O(1)
  string length, whole-program optimization in the builds, and russia.su's
  fused compare-and-branch and ordered dispatch.
- CI runs quick tests on pull requests and the full `run_all.sh` on
  releases; releases install winflexbison from GitHub.

### Fixed
- Moscow's runtime: a kernel command called from inside another one
  (a program `run` calls the kernel) took a fresh 1 MiB VM area every
  time, so the installer ran out of memory once its disk calls went
  through the kernel; each depth now has its area, made at boot.
- Moscow's runtime: declaring a struct whose name a calling program had
  declared changed that program's type, in memory the inner program gave
  back when it ended; the shell broke after running the Mbl editor. A
  declaration now makes a new type over the old one.
- The VM's `LOAD_VAR` leaked its register's old value.

## [0.4.8] - 2026-10-22

### Added
- `bread(v): dev lba [count [sector]]` and `bwrite(n): dev lba bytes [sector]` read and write whole sectors of a disk image or raw disk (`\\.\PhysicalDriveN`, `/dev/sdX`) as byte vectors; `bsize(n): dev` sizes one and `bdevices(v):` lists the storage devices with path, size, kind (HDD, SSD, flash, virtual), bus, model and sector size (Windows storage IOCTLs, Linux `/sys/block`). `crc32(n): data [from [count]]` joins the hashes. Mirrored in russia.su.
- Stalin (`src/stalin/stalin.su`), the partition editor: with no command it lists the storage devices; `show`, `mkimg`, `init gpt|mbr`, `add`, `rm`, `edit`, `wipe` and `types` read and write GPT (both headers and arrays, CRCs, UTF-16 names, attributes, 512 and 4096-byte sectors) and MBR tables (boot flag, CHS, extended partitions with their logical ones read), and recognise ext2/3/4, NTFS, UFS1, UFS2/FFS2 (also inside a BSD disklabel), FAT, exFAT, XFS, Btrfs and swap. `--dry-run` shows the sectors a command would write; raw disks need `--yes`. Checked against util-linux `sfdisk --verify`, `fdisk` and `blkid` on a 20 MB image. Test: `tests/stalin_test.su`.
- `keybind(_): "Mod+F1" "help(_):"` binds a REPL key (Ctrl/Alt/Shift with a..z, 0..9, F1..F12; Mod is Alt) to a line that runs when the key is pressed; one argument reads a binding, none lists them, an empty line unbinds. Works in bestline (xterm, VT220, rxvt, Linux console sequences), the Windows console editor and russia.su's REPL, which on a terminal now reads lines in raw mode (echo, Backspace by UTF-8 character, Ctrl-C, Ctrl-D/Ctrl-Z) and asks the new `keybind_match(line): bytes` builtin about each key. On Windows `terminal_getch` delivers F1–F12 (with modifiers) and Alt chords as xterm bytes instead of dropping them. Test: `tests/keybind.su`.
- `prompt(answer): "To be or not to be?"` asks an AI model through the `curl` program, Anthropic Messages or OpenAI-compatible Chat Completions, configured with `USSR_AI_PROVIDER`, `USSR_AI_URL`, `USSR_AI_MODEL`, `USSR_AI_KEY` and friends; `prompt(_)` prints the answer. The key never appears on a command line. Test: `tests/prompt.su` with canned responses in `tests/ai/`.
- `alias(_): "ll" "ls" "-l"`: `ll(_): x` then runs `ls(_): "-l" x`; the target may be a program, builtin, function or another alias. Expanded in lines typed at the REPL only (ussr's and russia.su's), never in scripts. One argument returns the words, none lists them, `""` removes one. Tests: `tests/shell/run_shell_tests.sh`.
- `moscow.su` from the home folder (`HOME`, else `USERPROFILE`) runs before the current folder's; `USSR_MOSCOW` names the only startup file to run, or none when empty. `tests/run_all.sh` points `HOME` at an empty folder so a personal `moscow.su` cannot change results.
- `try(failed): "function" arg ...` calls a function and catches an error in it: the call ends, the program carries on, `failed` is 1 (the error is still reported), else 0. Test: `tests/try.su`. Not yet in scripts run by russia.su.
- russia.su's REPL carries on after a runtime error in an entry, as ussr's does, and reports it with ussr's two lines (`process N (init) failed`); it runs each entry through `try`. Tests: `tests/repl/run_repl_tests.sh`.
- REPL history file `~/.ussr_history` (`USSR_HISTFILE`, empty for none; `USSR_HISTSIZE`, default 1000): loaded at start into Up/Down history and history-based completion, each typed line appended at once, trimmed on start; only when stdin is a terminal. Shared by bestline, worstline and russia.su's REPL, which also gains Up/Down history.
- `help(_):` lists the builtins; `help(_): "name"` shows one command's usage; topics `syntax`, `keys`, `ai`.
- `ussr -c script.su [out.ru]` (`--compile`) compiles to a `.ru` bytecode file without running it; `ussr program.ru` validates and runs it (signature, format and VM ABI versions, CRC-32, bounds). Blocks passed to commands (`@` chaining) are stored as syntax (format 3) and run as from source; `tests/ru/blocks.su` round-trips one.
- Built-in `Vec2`/`Vec3` struct types with `+ -`, scaling by `* /` and `= !=` in expressions; `src/libs/vectors.su` adds `vdot`, `vcross`, `vlen`, `vnorm`, `vlerp` and more.
- `getenv`, `setenv` and `unsetenv` builtins (UTF-8 on Windows).
- `pop(item): v` removes and returns a vector's last item (error on an empty vector); tests in `tests/oop/vector_pop.su`.
- REPL prompts from `PS1` and `PS2` with `\u \h \w \W \v \$ \\` escapes; piped stdin works on every platform.
- Builtins for apps written in USSR: `list_dir`, `is_dir`, `getcwd`, `make_dir`, `rename_path`, `remove_file`, `remove_dir`, `read_line`, `typeof`, `fail`, `chr`.
- `copy_file(ok): from to` copies one file byte for byte (0 ok, 1 failed); it never replaces an existing destination and refuses directories. Test: `tests/copy_file.su`.
- Preprocessor `$once` include guard and `__MAIN__` for files that are both a library and a program.
- `src/libs/strings.su` (number/text conversion, UTF-8 helpers) and `src/libs/vectors.su`.
- Mbl: UTF-8 (Russian) editing by character, count prefixes, `w`, `cw`, and multi-level undo `u` / redo `Ctrl+R`.
- Tver: directory selection with Insert, held-arrow repeat, direct launch with `ussr src/tver/tver.su`, F5 copy (directories recursively) and F7 new directory.
- Tula: DXF read/write, zoom, adaptive grid, toolbar, direct launch with `ussr src/tula/tula.su`.
- Petersburg: canvas and toolbar widgets, `keyup`/`focus`/`wheel` events, event injection for tests, timers while the GUI runs.
- russia.su assembles and runs textual UUASM (`.ua`).
- Continuous integration (`.github/workflows/ci.yml`): Ubuntu with GLFW under Xvfb, Ubuntu without GLFW, and Windows (MSVC, GLFW 3.5.1) build and run every test on pull requests and pushes to `main`.
- Function-local variables: every call has its own parameters, return variable and every variable the function assigns, so helpers and recursion no longer overwrite each other's temporaries (before, `fib(a): m1` / `fib(b): m2` style recursion computed `fib(20)` as 1). Names a function only reads are globals. `global(_): names` declares shared state, at the top level for every function or inside one function; `global(_): "*"` restores the old behavior. `eval` inside a function uses its locals; processes started in a function see them as globals. The compiler warns (`file:line: warning:`) about reading a local before setting it, setting a local only other code reads, and reading a global that is only ever set as a local. Variable accesses inside functions are resolved at compile time. See "Variables in functions" in the manual; tests in `tests/locals.su`, `tests/locals_legacy.su`.
- Compile errors say where and why: `file:line: reason`, with the original file and line also inside `$include`d files (the preprocessor keeps a line map). Every compiler failure path reports its command; syntax errors and bad characters use the same format; the REPL reports `<stdin>:N`, `eval` text `<eval>:N`. `tests/errors/run_error_tests.sh` checks 22 bad programs.
- `tests/run_all.sh` runs every suite, checks each standalone test script against `tests/expected/` (stdout, stderr, exit status) and runs the GUI tests; `--update` rewrites the expectations.
- Preprocessor `$elif defined(NAME)` (also `defined NAME` without parentheses) for `$if`/`$ifdef` chains; the first true branch wins, `$else` only when none did. Test: `tests/pp_elif.su`.
- Ural icon `src/ural/ural.ico`, generated by `src/ural/icon.py`.
- Pobeda 3.5: marked fixed pitch, plain `Pobeda` family name, consistent line metrics, box drawing/blocks/shades, Russian punctuation (`«» „“ № – …`), smaller and seam-free outlines (see `fonts/README.txt`).

### Changed
- `src/parser.y` has no bison conflicts (was 3 shift/reduce, 40 reduce/reduce): a newline is its own empty command line, and inside `{}` a negative number is unary minus folded back into a literal. `docs/grammar.bnf` and the Vim, Notepad++, TextMate and tree-sitter highlighters follow the current lexer and parser.
- Integers are 64-bit on every platform (they were C `long`, 32-bit on Windows: a literal like 3000000000000 was cut to 32 bits, so `tests/math/test_log_hypot.su` printed 3.037e+09 instead of 5e+12, and overflow hung `str_from_number`). `+ - *` wrap around instead of being undefined, `x % -1` no longer traps, integer `=`/`<` are exact beyond 2^53, a shift count outside 0..63 is an error, an out-of-range literal is a compile error, `random64` gives 64 bits and `time` does not stop at 2038 on Windows. `str_int_limit` returns a constant 2^62. `.ru` VM ABI 3. Tests: `tests/int64.su` (also a `.ru` round trip).
- **Breaking:** variables assigned inside a function are local to the call unless declared with `global(_)`. Programs whose functions share state through undeclared variables need a `global(_): ...` line (the compiler warnings name the variables) or `global(_): "*"`. In a program with `init`, top-level commands still do not run, so state set up in `init` must be declared global. Mbl, russia.su (with uuasm.su) and Tula's DXF error flag were migrated this way; Tver and the libraries needed nothing.
- Mbl's undo and redo histories are stacks built on `pop` instead of vectors with separate size counters.
- `.ru` format 2, VM ABI 2: functions carry their local names, `LOAD_VAR`/`STORE_VAR` their resolved scope. Format 1 files are rejected; rebuild them.
- Tver and Tula are now written in USSR (`src/tver/tver.su`, `src/tula/tula.su`); their C sources were removed. Petersburg stays native.

### Fixed
- Output order: `ussr` flushes its stdout before starting a program, so a program's output no longer comes out ahead of what was printed before it when stdout is a pipe or file.
- russia.su's REPL passed `null` for every argument of an external program (`echo(_): "x"` printed `null`); scripts were not affected.
- Windows `ussr_process_run`: the temporary files for a child's stdin and captured stdout were opened non-inheritable, so the child never saw them (no caller used either until `prompt`).
- `math.su`: `tan`/`ctg` guards used `==` instead of `=`.
- REPL no longer hangs reading redirected stdin on Windows.
- REPL on Linux and macOS prints the `PS1`/`PS2` prompts for piped input too, as on Windows and as documented.
- `init`'s return value is the exit status: 0..255 are passed through (they all became 1), other integers give 1 (they gave 0). `-e` errors exit with 1 instead of 255. `tests/exit/run_exit_tests.sh` covers source, `.ru` and `-e`.
- An unexpected character no longer ends the program silently at that point: the lexer reported it but the parser treated it as end of input and ran the rest.
- `break` or `continue` outside any loop is a compile error; at the top level they jumped back to the start of the program and looped until the step limit.
- Line numbers in syntax errors restarted from the previous parse (load, eval, the REPL) and counted lines removed by the preprocessor.
- Petersburg read a freed widget when a window with children was destroyed (crash when a window closed).
- Unused `set(pi)` statements removed from `cos` and `atan` in `math.su`.
- The manual listed `==` as the equality operator; it is `=`.
- `finv_sqrt` works again: the bytecode VM had no route to it, so every call failed.
- `ussr-ubuntu.mk`: `make -j` no longer runs bison twice in parallel.
- `tests/duffs_device.su` is valid USSR now (unrolled `do`/`loop` with `choose` fall-through); `tests/math/*.su`, `tests/lib_io.su`, `tests/lib_math_bytes.su` and `tests/ln_probe.su` include the libraries by their path relative to the test, so they run from any directory.

### Documentation
- `docs/RU_BYTECODE_FORMAT.md`: `.ru` layout, validation and versioning.
- User manual: `-c`/`.ru`, prompts, environment variables, vectors; READMEs and changelogs for Tver, Tula and Petersburg.

### Maintenance
- Test runners: `tests/ru`, `tests/mbl`, `tests/vectors`, `tests/repl`, `tests/russia`, GUI tests in `tests/gui`, `tests/matrix_mul.su`, `tests/env_test.su`, `tests/lib_strings.su`.

## [0.4.7] - 2026-10-20

### Added

Added UUASM assembler layer for USSR VM
Added basic non-crypto sockets support
Added ukraine.su HTTPd and web framework
Added ural.su native package manager
Added tver.su a two-panel file manager
Added tula.su general-purpose 2D CAD application  
Added petersburg.su cross-platform GUI/widget layer for USSR
Added pobeda.ttf monospace font for USSR programmers 

### Documentation

Documented new sub-projects
Documented UUASM spec

### Maintenance

Added test ukraine web app
Added first USSR packages server URL https://tpmme.me/USSR

## [0.4.6] - 2026-10-12

### Added
- **Core Scheduler & Multithreading:**
  - Added a cooperative multithreading scheduler modelled on the FreeBSD kernel featuring a run queue, timer event queue, and quantum-based preemption at instruction boundaries (written from scratch without pthreads or libevent/libev).
  - Added `async(p): name args...` and `await(r): p` commands for spawning and joining scheduled processes with fork-style variable copying.
  - Added `sleep(_): ms` and `yield(_): 0` commands for timer events and voluntary context switching.
  - Added `process(_): name` definition marks and `load(p): "file.su" ["entry"]` execution levels for running files as isolated scheduled processes.
  - Added fork-exec integration ensuring external system commands only block the calling scheduled process via the event queue.
- **Runtime & VM Core:**
  - Added an incremental garbage collector along with the explicit `gc(_): 0` command.
  - Added `elif` / `else` conditional block chains as plain executable commands.
  - Added native `io.su` stream primitives to the `russia.su` bootstrap VM: `open_file`, `close_file`, `write_file`, and `read_file` supporting standard C-style modes (`r`, `w`, `a`, `rb`, `wb`, `ab` and `+` variants).
  - Added `bytes.su` performance optimizations (`set_bytes` / `clear_bytes` memset analogs) directly to the bootstrap VM.
- **Standard Library Builtins:**
  - `io.su`: `open_file`, `close_file`, `write_file`, `read_file`
  - `standard.su`: `random64`, `seed_random64`, `time`
  - `math.su`: `sin`, `ln`, `M_PI`, `M_E`
  - `bytes.su`: `set_bytes`, `clear_bytes`
- **Testing:**
  - Added the `boot_lib.su` bootstrap test.
  - Extended `lib_io.su` to cover file appending, binary modes, and counted-read boundaries.
  - Added `sin ln exp cos tan ctg abs pow ceil floor asin acos atan atan2 grcirc_dist log2 log10 hypot cbrt` commands to `math.su`
  - Added a canonical TextMate grammar at highlighters/TextMate/ussr.tmLanguage.json covering the 0.4.6+ surface (scheduler commands, io/bytes/math primitives, `$if`/`defined`, `M_PI`/`M_E`, hash sigils); the tree-sitter copy in highlighters/tree-sitter/syntaxes/ is updated to match
  
### Changed
- **Breaking API Change:** `set_bytes(_): value vec` and `clear_bytes(_): vec` now fill the entire target vector (memset-style notation). The legacy `vec value count` and `vec count` parameter footprints have been fully removed.
- **System Renames:** Re-branded the bootstrap subsystem from `ussr.su` to `russia.su` and the native built-in editor from `vibe.su` to `Mbl.su`.

### Fixed
- **Math Library:** Fixed critical accuracy degradation in `math.su` `ln`. The previous degree-12 polynomial approximation contained a broken constant term (causing `ln(1)` to yield -3.1 and `ln(e)` to yield -0.33). Replaced with a mathematically rigorous atanh series `2*(z + z^3/3 + z^5/5 + ...)` paired with range reduction, restoring full double-precision accuracy.
- **Stability & Memory Fixes:** 
  - Resolved an ASAN-verified use-after-free vulnerability triggered when spawning external commands from within active scheduled processes.
  - Fixed a routing bug where asynchronous external-command execution results failed to reach their target return variable.
  - Fixed negative integers printing bug

### Documentation
- Completed comprehensive user manual updates covering the new cooperative scheduler architecture, `async`/`await` primitives, process hierarchy, memory management (`gc`), sequential conditional chains, and all core library modules (`io` / `bytes` / `math` / `standard`).

### Maintenance
- Added extensive validation suites: `async.su`, `process_load.su`, `gc.su`, `lib_io.su`, `lib_math_bytes.su`, `boot_async.su`, `boot_load.su`, and `boot_load_entry.su`.
- Completely refactored `conditionals.su` to leverage the new `elif` syntax.
- Added Duff's device analog test
- Added winner quine test
- Added pobeda.ttf font for casual USSR programming

## [0.4.5] - 2026-10-5

### Added
- Added advaced control blocks syntax `@[]`
- Added Kimi K3 `ussr.su` bootstrap attempt
- Added TreeSitter grammar
- Added parts of library math.su bytes.su io.su standard.su
- Added vibe.su builtin text editor
 
### Documentation
- Upadated docs

### Maintenance
- Fixed failing tests
- Added chain.su test

## [0.4.4] - 2026-09-28

### Added
- Added basic autocomplete in REPL mode
- Added template output(Hello 99 Bottles of Beer)
- Added `for(_): {i < MAX}` loops
- Added `else (_): elif(_): choose(_): option(_): default(_): break(_):` conditional constructions
 
### Documentation
- Uploaded some tests as [Rosetta Code](https://rosettacode.org/wiki/Category:USSR) tasks

### Maintenance
- Added 99bottles.su fibs.su fac.su euclid.su and 100doors.su tests
- Fixed failing tests

## [0.4.3] - 2026-09-22

### Added
- Added random64 seed_random64 scan get time builtins
- Added chaining and redirecting output to file or named pipe
- Added script entry points
- Added cd builtin and basic shell PWD manipulation
- Added quadratic equation test
- Added do(_): loop(_): {cond}
### Documentation
- Updated documentation

### Maintenance
- Fix failing tests
- Added Notepad++ syntax highlighter
- Added VIM syntax highlighter

## [0.4.2] - 2026-09-16

### Added
- Added basic programming language facilities.

### Documentation
- Added user manual VM and OOP specifications

### Maintenance
First release

- Adopted the Conventional Commits specification.
- Added CHANGELOG.md