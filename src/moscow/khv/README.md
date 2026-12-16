# KHV Control Room

KHV is an experimental part of the first Moscow kernel. It runs small
32-bit and 64-bit x86 programs directly with AMD SVM. Use trusted test images on a
development machine. The backend has been exercised under emulated SVM,
and still needs validation on physical AMD hardware.

![KHV Control Room displaying the serial echo guest on the SVM test build](../../../docs/images/khv.png)

## Starting a guest

1. Build the Moscow disk with `make -f moscow.mk img`. Use a writable
   installation for persistent configurations. Enable AMD SVM in firmware.
2. Sign in as the master admin on a machine with AMD-V and nested paging.
   Moscow starts the Control Room with the desktop. To reopen it, double-click
   **KHV Control Room** on the Kremlin desktop or enter `kvh(_):` in Rush.
   The Apps folder shortcut and `run(_): "khv"` also work.
3. Choose **New**, enter a name such as `alpha`, keep the default 2 MiB and
   `demo.bin`, then choose **Save**. The Control Room copies the bundled
   serial echo ROM into the private directory on first use.
4. Choose **Start**. After the greeting appears, type a few keys.
   Escape halts the demo. **Pause** and **Resume** preserve the CPU and RAM.
   **Stop** releases the slot and discards RAM. Stop before editing or
   restarting a halted guest. Closing the window leaves guests running.

The desktop shortcut is offered on eligible hosts. The kernel checks the
CPU independently of the shortcut and environment. It rejects a reported
hypervisor, an existing SVM owner, missing AMD SVM or NPT, and firmware
disablement. CPUID cannot prove physical ownership if a hypervisor hides
itself. There is no nested mode or user override.

![KHV shortcut and Control Room on the Kremlin desktop in the SVM test build](../../../docs/images/khv-desktop.png)

## Device tree

Each machine has one canonical UNO record. The filename stem is its ID.
For example, `/home/ted/khv/alpha.uno` contains this single line.

```text
KHV{cpu=CPU{cores=1,bits=32},ram=RAM{mib=2},boot=ROM{file=`demo.bin`},serial=UART{port=1016}}
```

The kernel accepts this field order and spelling, with optional outer
whitespace and at most 1024 bytes. IDs and ROM stems start with an ASCII
letter or digit and contain up to 31 letters, digits, hyphens or underscores.
The ROM must be a local `.bin` file in the same directory. **Reload** picks
up manual edits. Stop a guest before replacing its files.

Up to four guests can occupy slots. Each has one vCPU, 1–512 MiB of private
RAM and a polled serial port. Large guests require a contiguous host
physical memory range. A 512 MiB guest was tested with 2 GiB of host RAM. Guest tasks share the host CPU. A timer
interrupt or a bounded set of I/O exits returns execution to Moscow.
The kernel owns the nested page tables, intercept maps, registers and VMCB.
The worker can request a slice only for its own assigned slot.

## Rush commands

```ussr
khv(code): "host"
print(_): code
khv(state): "start" "alpha"
khv(state): "status" "alpha"
khv(text): "screen" "alpha"
print(_): text
khv(rc): "key" "alpha" 65
khv(state): "pause" "alpha"
khv(state): "resume" "alpha"
khv(state): "stop" "alpha"
```

Use **VGA / Serial** in the Control Room to select the VGA text console.
It displays the 80-by-25 color text buffer as plain text. Lowercase
letters, digits, Space, Enter and Backspace are sent as PS/2 events.

```text
khv(text): "vga" "alpha"
khv(rc): "vga-key" "alpha" 117
```

The VGA console displays text-mode shells. Graphical Linux desktops
need a graphics device and display backend.

The host result is 1 for available, -1 for a detected hypervisor or SVM
owner, -2 for an unsupported CPU and -3 for disabled SVM when reported
by VM_CR. A faulted guest retains its serial log and reports the decimal
SVM exit code until stopped.

## Writing a ROM

Assemble the included example with
`nasm -f bin src/moscow/khv/demo.nasm -o demo.bin`. The loader copies
1–65536 bytes at guest address 0x7c00 and starts there in the mode
selected by `CPU.bits`. Use 32 for protected mode or 64 for long mode.
The Control Room exposes this field when creating or editing a guest.
Use 16 for experimental reset-vector startup with a 64, 128 or 256 KiB ROM.
The ROM ends at 1 MiB and is aliased below 4 GiB. KHV starts the guest
at 0xfffffff0 with paging enabled and protected mode disabled.
Firmware can toggle protected mode through CR0.PE. KHV keeps its
bootstrap page tables outside guest RAM during POST. A 32-bit loader
can set CR4.PAE, install a page-aligned PML4 in CR3, set EFER.LME and
write CR0 with PE and PG set. KHV commits these settings together,
removes the bootstrap mapping and lets the guest select a long code
segment with a far transfer. Keep `CPU.bits=16` for a SeaBIOS guest.

KHV supports four-level paging for this transition. The intercepted
CPUID, EFER and control-register instructions must be unprefixed and
fit in a single page. KHV permits PSE, PAE, PGE, OSFXSR and OSXMMEXCPT in CR4.
After the switch, the guest handles page faults and can access CR2, load
CR3 and use INVLPG. Nested paging still bounds guest physical access. Firmware
string I/O and the bootstrap APIC probe end at the switch.
In firmware mode, INT and IRET use the guest vector table and stack.
Firmware can read its IDTR and GDTR and execute PAUSE in polling loops.
PUSHF and POPF operate on guest flags. Unprefixed
CPUID reports the AMD vendor ID with a synthetic family 6 model and
a limited feature set. KHV reports host-supported MMX, SSE3, SSSE3,
CX16, SSE4.1, SSE4.2, POPCNT and LAHF/SAHF alongside its baseline
features. The additional instructions use integer registers or the
existing x87 and XMM save area. Leaves 0, 1, 0x80000000 and
0x80000001 are defined. Others return zeros. The guest has private x87 and XMM
state. KHV models guest EFER, including SCE in long mode, and guest GS_BASE. KHV accepts legacy x87 latch and
reset byte writes to 0xf0 and 0xf1. The VGA color CRT controller at
0x3d4/0x3d5 stores the text cursor position (indices 0x0e and 0x0f).
It does not render a display. SeaBIOS sees
the QEMU fw_cfg signature probe at 0x510/0x511 as an absent device.
Port 0x92 reports A20 enabled. A20 stays enabled when the guest writes
the port. A guest reset request stops the vCPU with status
`reset requested`.

With 512 MiB and SeaBIOS, CorePure64 17.1 can load its kernel and
initrd, decompress Linux in long mode and enter the kernel. In a
serial-enabled test under emulated SVM, Linux programmed its syscall
MSRs, initialized the VGA cursor and probed PCI configuration. The
full ISO test reached userspace after Linux woke from its idle HLT.
With the AMD vendor ID and host-supported MMX exposed, glibc passed
its ISA check and the standard startup scripts reached the normal
`tc@box:~$` VGA prompt. Sending `uname` through the guest keyboard
returned `Linux` and displayed the prompt again.

The i8042 auxiliary loopback command (0xd3) queues the supplied byte
and marks it as auxiliary data until the guest reads it.

An unrecognized MSR access in long mode delivers a guest #GP(0).
Linux can use its exception-table fixups to recover from these probes. The legacy
DMA page probe at port 0x87 reads 0xff to report an absent register.

Long-mode guests can program the SYSCALL and SYSENTER MSRs and the FS,
GS and kernel GS bases. KHV stores them in the guest VMCB and switches
them with VMLOAD and VMSAVE.

The I/O APIC at physical 0xfec00000 supports selector and data-window
access via the 32-bit MOV forms used during Linux discovery. It stores
ID and redirection entries and reports 24 inputs. Redirection entries
start masked. Interrupt delivery continues through the existing PIC
model.

Assemble `demo64.nasm` to try the long-mode serial demo. ESP is 0x7c00, EBX holds the RAM size in bytes, interrupts are off
and the flat code and data selectors are 8 and 16. The guest GDT starts
at 0x500. In 32-bit mode, the page directory is at 0x1000 and the page
tables start at 0x20000. In long mode, the PML4, PDPT and page directory
are at 0x1000, 0x2000 and 0x3000, with 2 MiB identity mappings. Nested
paging bounds access to the configured guest RAM.

Use byte I/O. OUT to 0x3f8 or 0xe9 appends printable ASCII or LF to the
serial log. IN from 0x3fd reports transmitter ready and bit 0 indicates
a pending key. IN from 0x3f8 consumes that byte. In a reset-ROM guest,
HLT with interrupts enabled waits for a virtual IRQ, including after
the switch to long mode. HLT with interrupts disabled ends execution.
Unsupported control-register changes, other MSRs, CPUID outside firmware
mode and unhandled device I/O stop the guest. Booting an ISO requires
a guest BIOS ROM. VGA support covers text mode and the text cursor.

## PCI configuration

Each guest has a private PCI bus with a synthetic host bridge at
`00:00.0` and a compatibility-mode IDE controller at `00:01.0`.
Use dword accesses to `0xcf8` and aligned byte, word or dword accesses
to `0xcfc–0xcff`. Disabled and absent targets read as all ones.
The IDE command register's I/O enable bit controls the primary ports.
BARs are fixed at zero and DMA is unavailable. No access reaches host PCI.

## Legacy DMA initialization

Each guest has two independent 8237 controller register sets. SeaBIOS can
reset both controllers, set channel modes and unmask the cascade channel.
KHV supports byte access to channel masks and reports idle status. There
are no DMA transfers, address or count registers, or host DMA accesses.
The ATAPI controller continues to use programmed I/O.

## Legacy interrupt controllers

KHV emulates the initialization sequence of the two 8259 PICs on
ports 0x20/0x21 and 0xa0/0xa1. Each guest keeps independent vector
bases, cascade configuration and interrupt masks. The controllers
accept end-of-interrupt commands and track IRQ0 in service. Other
interrupt sources and request-register reporting remain unsupported. The firmware can read a synthetic local APIC version
register at 0xfee00030. Other local APIC operations remain unsupported.

## Programmable interval timer

Ports 0x40–0x43 support binary counter loading, count latching and
SeaBIOS's channel 0 count read-back command. Counter reads approximate
a periodic countdown using Moscow's 100 Hz tick. Channel 0 mode 2
delivers IRQ0 to firmware through the primary PIC and can wake an
interrupt-enabled HLT. Exact mode timing and the channel 2 gate and
output on port 0x61 remain unsupported.

## PS/2 firmware probes

The polled i8042 on ports 0x60 and 0x64 handles controller self-test,
configuration, port enable and disable, keyboard identification and reset.
The auxiliary port reports a resend for an absent mouse. Interactive input
still uses the serial console. Keyboard IRQs and scan code delivery remain
unsupported.

## Checks

Assemble `nasm -f bin tests/khv_irq.nasm -o irq.bin` and run it as a
16-bit reset ROM. It waits in HLT for two PIT interrupts, acknowledges
each through the PIC, and prints `P` before halting with interrupts off.


Assemble `nasm -f bin tests/khv_ps2.nasm -o ps2.bin` and launch it as a
32-bit flat guest. It checks controller configuration, reply ordering and
auxiliary status. Expect `P` followed by a halt, or `F` on failure.

Assemble `nasm -f bin tests/khv_pit.nasm -o pit.bin` and run it as a
32-bit flat guest. Expect `P` followed by a halt, or `F` on failure.

Assemble `nasm -f bin tests/khv_pic.nasm -o pic.bin` and launch it as
a 32-bit flat guest. It checks the interleaved SeaBIOS setup sequence,
interrupt masks, idle status, end-of-interrupt commands and single-mode
reinitialization. Expect `P` followed by a halt, or `F` on failure.

Assemble `nasm -f bin tests/khv_dma.nasm -o dma.bin` and launch it as
a 32-bit flat guest. It checks independent controller resets, cascade
setup, mask changes and idle status. Expect `P` followed by a halt.
`F` indicates a failed check.

Assemble `nasm -f bin tests/khv_cpu.nasm -o cpu.bin` and use it as a
16-bit reset ROM. It prints `P` and halts after testing software interrupt return,
descriptor-table reads, the EFLAGS.ID
toggle, CPUID leaves and absent fw_cfg signature. Failure prints `F`.

Assemble `nasm -f bin tests/khv_transition.nasm -o transition.bin` and
start it as a 16-bit reset ROM. Expect `P` and a halt. It switches
through protected mode into 64-bit code at a nonidentity mapping,
checks EFER, verifies XMM15 survives a CPUID exit and reads back the
low byte of the text cursor position. Assemble with `-DBAD_CR3` to
check rejection of an out-of-RAM page table (SVM exit 19), or
`-DBAD_EFER` to check rejection of guest SVME (SVM exit 124).

Assemble `nasm -f bin tests/khv_pci.nasm -o pci.bin` and launch it as
a 32-bit flat guest. Expect a halted guest with `P` on its serial console.
`F` indicates a failed PCI check.

`./ussr tests/khv_device.su` checks the UNO round trip and rejects invalid
memory sizes, filenames and records. The Moscow QEMU suite checks that
a virtual host cannot start a guest. On hardware, use the demo procedure
above, start a second machine with the same ROM and verify that input
and pause state stay local to the selected machine.

### Experimental ATAPI CD-ROM

Place a sector-aligned ISO beside the guest definition using the same
stem. For example, `alpha.uno` attaches `/home/ted/khv/alpha.iso` when
the guest starts. The primary IDE master serves the image read-only.
Keep the file in place while the guest runs. The device reads one
2048-byte block at a time from Belarus.

The current device handles scalar PIO and a subset of ATAPI packet
commands including IDENTIFY PACKET DEVICE, READ CAPACITY and READ(10).
Firmware and flat guests can use `REP INSW` and `REP OUTSW` on port
0x1f0 with 32-bit offsets and identity-mapped RAM. OUTSW supports
SeaBIOS’s ES segment override. KHV checks the segment and RAM bounds before
each batch of up to 512 words. Forward INSW batches can copy 1024 bytes
directly from the device buffer. Short and reverse requests use the
word path. Other string I/O forms stop the guest.

Assemble `nasm -f bin tests/khv_atapi.nasm -o atapi.bin` and launch it
as a flat 32-bit guest with CorePure64-17.1.iso copied to `atapi.iso`.
The test reads the primary volume descriptor at sector 16, checks its
`CD001` signature and verifies a backwards IDENTIFY transfer. Expect
`P` followed by a halt, or `F` on failure.
