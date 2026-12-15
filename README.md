<p align="center">
   <img src="https://img.shields.io/github/license/notlibrary/USSR" alt="License	">
   <img src="https://img.shields.io/github/manifest-json/v/notlibrary/USSR" alt="Version">
   <img src="https://img.shields.io/github/actions/workflow/status/notlibrary/USSR/release.yml" alt="Build">
</p>

# USSR Unified Shell Script REPL

![Kremlin, the USSR desktop, on Moscow: Mbltishi, the terminal, runs the USSR shell, which prints hello world](docs/images/kremlin.gif)

Programming Language with unique grammar resembling TCL and Conventional Commits
Designed by me coded with ChatGPT after accidental prompt

>delegate syntax; retain responsibility.

I share 0.1 version with `hello.su` first program in it

Perhaps it evolves fast to something big No promises or insight unfortunately
It's 3 in 1 now actually cross-platform shell + widget library programming language + scripts packages and OS + coding agent 

.su file extension means "script user" not that you think

The language/toolchain uses three file extensions: `.su` is USSR source,
`.ua` is textual UUASM (USSR Ukraine assembler), and `.ru` is the intended
final VM binary bytecode. The CLI runs all three; `.uuasm` is retained
as a compatibility suffix for assembler source. `ussr -c script.su [out.ru]`
compiles without running, and `ussr out.ru` runs the result (format:
[docs/RU_BYTECODE_FORMAT.md](docs/RU_BYTECODE_FORMAT.md)).

```USSR
	#ЗДОРОВО МОРЯЧОК
	emerge(report): "K-152"
	print(aye): "BOOM!"
```

The actual list of epithets are:

- General Purpose
- Scripted 
- Multi-paradigm 
- Interpreted
- Object oriented
- Open source
- Free 
- Dynamically typed
- Shell
- Preprocessed 
- Imperative
- Functional
- Self-referencing
- Partially AI designed
- Command
- Control
- Virtually executed
- Portable
- Multiplatform

The language is deliberately designed for working with low-quality code *en masse* with zero equipment
You can shout it commands without a pencil standing on construction site fab or in military or city crowd and be understood

Because of AI development we achieved near impossible performance USSR interpreter written in USSR russia.su is up
in less than a man month there are even own vi clone Mbl.su (vi->wi->mi->Mbl quality is mediocre but nobody cares
the whole thing is running forward like a steam engine now it's all about quantity how much tests lines of code rosetta tasks interpreted commands gigabytes
and other statistical parameters you can imagine

The project uses real existing geographical toponyms or cultural significant objects to name it's scripts 
e.g. tula.su - 2D CAD ural.su - package manager ukraine.su - httpd daemon and framework tver.su - file manager russia.su - bootstrapped interpreter petersburg.su - gui library 
kiev.su - main USSR configuration file etc
few exceptions are Mbl.su - text editor ver - SCM version control system git analog and no-name std library with shared functions package called library
install.su - Moscow kernel installer and top level packages fonts tests docs highlight

Newer subprojects (each has a `box.uno` in `src/<name>/`; all of them have code now: the second wave is finished):

- dubna.su - PostgreSQL client: protocol 3.0, TLS, SCRAM-SHA-256, parameterised queries (working: `src/dubna`)
- omsk.su - image thumbnails: PNG and baseline JPEG in, a 200x200 JPEG out, in pure USSR (working: `src/omsk`)
- kgb.su - Knowledge Giga Base, fact-oriented Markdown knowledge base: folders are objects and categories (working: `src/kgb`)
- klin.su - GUI calculator, programmer, scientific and casual in one (working: `src/klin`)
- kremlin.su - GUI desktop manager, a full-screen desktop on ~/kremlin (working: `src/kremlin`)
- novgorod.su - anonymous HTTPS image forum for programmers with lightweight markup (working: `src/novgorod`)
- ryazan.su - secure socket library: TLS and HTTPS on Schannel or OpenSSL (working: `src/ryazan`; ukraine.su serves HTTPS and `prompt(_):` reaches AI providers through it)
- kazan.su - HTTP and HTTPS browser with Ryazan, DOM, CSS, limited JavaScript via WebAssembly and Petersburg ([Kazan](src/kazan/README.md))
- ver.su - distributed version control with Dubna KV ([Ver](src/ver/README.md))
- tatarstan.su - three-pane plain-text IMAP and SMTP mail client ([Tatarstan](src/tatarstan/README.md))
- siberia.su - GUI spreadsheet: formulas, flat ODF (.fods) and CSV (working: `src/siberia`)
- novosibirsk.su - GUI document editor with system fonts, split from Siberia: flat ODF text (.fodt) and .txt (working: `src/novosibirsk`)
- Mbltishi.su - the desktop's terminal: the USSR shell in a Petersburg window on Moscow, started from Kremlin (working: `src/Mbltishi`)
- moscow.su - amd64 kernel: a NASM two-stage boot loader starts a NASM USSR runtime (a `.ru` VM on bare metal) that runs moscow.ru, which mounts a Belarus root file system and runs russia.su (the self-hosted interpreter) as its shell with kernel commands like ls(_):, cat(_):, run(_): and install(_):; a terminal console (raw keys, ANSI on VGA) that runs the Mbl editor from its source; an e1000 driver and its own TCP/IP stack (DHCP, ARP, ICMP, TCP) behind the Murmansk firewall that serve Novgorod over HTTP and, with BearSSL loaded as a C library, HTTPS; windows: Petersburg in `/lib/gui.so` on a software OpenGL and a GLFW of its own on the VGA framebuffer, so Kremlin, Mbltishi and Tver run on it, and an installed system boots into the desktop; tasks: `spawn` runs programs side by side, each in an address space of its own (page tables, demand paging, TLSF heaps), switched by the timer; boots from the Belarus install disk, tested in QEMU (working: `src/moscow`)
- belarus.su - the USSR file system: inodes whose block maps are B+ trees from file block index to disk LBA, directories as files of entries; mkfs, ls, put, cat, fsck on disks and images, and Moscow's root (working: `src/belarus`)
- murmansk.su - the firewall of Moscow's network stack: ordered allow/deny rules and policies, stateful, rules in /etc/murmansk.rules, `fw(_):` (working: `src/murmansk`)
- install.su - the USSR installer: `install(_):` in Moscow asks about the disk and partitions, makes a Belarus partition with Stalin and copies USSR onto a virtual disk that then boots (working: `src/moscow/install.su`)
- stalin.su - partition editor: lists HDD/SSD/flash devices, edits GPT and MBR tables, recognises ext4, NTFS, UFS, FFS2 and Belarus (working: `src/stalin`)
- usa.su - C compiler written in USSR: C99 in, `.ru` bytecode out, with its own C library; builds pikchr, lemon and tpm (working: `src/usa`)
- sochi.su - Preferans for three by the Sochi rules, peer to peer over UDP with LAN discovery and chat (working: `src/sochi`)
- lenin.su - the brain center: refines a prompt, spins it through a centrifuge of AI models, measures the answers with your test and extracts the best (working: `src/lenin`)

Moscow, the amd64 kernel, booting in QEMU with russia.su as its shell:

![Moscow booting in QEMU and running print(_): "Hello, world!"](docs/images/moscow.gif)

The **ROUND stack** is the project's mainline: Ryazan (TLS) under Ukraine
(HTTP) under Novgorod (the forum), with Omsk (image thumbnails) making
Novgorod's 200x200 previews and Dubna (the PostgreSQL client) under
Novgorod's `--db`.

```bash
ussr src/novgorod/novgorod.su          # Novgorod on https://localhost:8443/
ussr src/novgorod/novgorod.su --db "postgres://forum:secret@localhost/forum"
```

```USSR
$include "ural.su"
instsall(code): "ukraine russia"
```

or(if you prefer classic shell)

```bash
ural install ukraine russia
```

USSR is a bug-ridden project critical simple system crippling bugs may appear RANDOMLY in any time any place AI won't help much too big context
Examples: it can't print negative numbers else branches is broken e.t.c

USSR inherits it's mother state traits dramatic fate giant size uselessness dictatorship dissolution betrayed population
interpreter in suicide war against own assembler

USSR has a piece of ware for each decade of the computing since the PDP-11 vi fans of 70s to the AI vibe coders of 20s

It doesn't want to replace(you can't replace the lies that let a thousand days go)
Linux or Windows instead USSR refines enriches and complements with it while following it's own 8 tracks 


USSR is a neuroslopware it's created entirely by prompting an AI with beforehand refined prompt followed by enrichment results with the next AI "centrifuge"

USSR is vibe coded meaning the current development vector uncontrollably jumps from one subproject to another

Have you ever tried to edit 100 interconnected programs with AI and not get mad? This is it

<img width="1536" height="1024" alt="USSR Compilation Pipeline Infographic" src="https://github.com/user-attachments/assets/bd7b768f-d02b-4fc3-bde6-009b68e75875" />

Desktop applications run straight from their sources with a GLFW-enabled
build:

```bash
ussr src/tver/tver.su [directory]     # Tver, two-panel file manager
ussr src/tula/tula.su [drawing.dxf]   # Tula, 2D CAD and DXF viewer
ussr src/klin/klin.su [sci|prog]      # Klin, calculator
ussr src/kremlin/kremlin.su [--window] # Kremlin, desktop on ~/kremlin
```

KGB, the knowledge base, runs in the terminal:

```bash
ussr src/kgb/kgb.su init zoo
ussr src/kgb/kgb.su --kb zoo add animals/mammals/cat legs: 4
ussr src/kgb/kgb.su --kb zoo where "legs>2"
```

Stalin, the partition editor, too; with no command it lists the storage
devices. Raw disks (`\\.\PhysicalDrive1`, `/dev/sdb`) need administrator
rights and `--yes`; an image file needs neither:

```bash
ussr src/stalin/stalin.su
ussr src/stalin/stalin.su mkimg disk.img 20M
ussr src/stalin/stalin.su init disk.img gpt
ussr src/stalin/stalin.su add disk.img --size 8M --type ext4 --name root
ussr src/stalin/stalin.su show disk.img
```

Sochi, three-player Preferans by the Sochi rules: the first copy hosts the
table, the others find it on the LAN (UDP port 33333) or join it by
address, and the three chat while they play:

```bash
ussr src/sochi/sochi.su                     # nickname, then the tables on the LAN
ussr src/sochi/sochi.su host --bots 2       # a table with two bots
ussr src/sochi/sochi.su join 192.168.1.20   # a table across the network
```

usa, the C compiler, closes the circle: C goes in, `.ru` bytecode comes out
and runs on the same VM as everything else:

```bash
ussr src/usa/usa.su hello.c        # writes hello.ru
ussr hello.ru
```

## Lenin, the brain center of the USSR

Lenin is the neuroslop code refining and enrichment AI agent (working:
`src/lenin`, see [its README](src/lenin/README.md)).

USSR itself is made by prompting an AI with a prompt refined beforehand, then
enriching what comes back with the next AI of the "centrifuge", by hand. Lenin
is that process as a program. Practice what you preach: if refined and enriched
neuroslop is better than classical software, then refining and enrichment have
to be a tool, and the tool has to show it.

```bash
ussr src/lenin/lenin.su --models models.conf --dir out --cycles 3 \
     --test "python test.py {file}" --ext .py "what you want"
```

It does the two operations of [neuroslop enrichment](research/README.md), set out
at length in [research/refine_and_enrich.md](research/refine_and_enrich.md);
[research/neuroslop_enrichment_and_refining.md](research/neuroslop_enrichment_and_refining.md)
has a model of them and proves the enrichment window in it: past some number of
candidates, a test that lets wrong answers through makes the winner worse, not
better.

- **Refining** works on the prompt. Prompt A, "make a text editor", and sub-task
  A, "it supports bold text", make prompt B, "make a text editor that supports
  bold text", until the prompt says what you really want. Sub-tasks are yours
  (`--task`), or found: with `--refine N` a model drafts code from the prompt,
  your test runs on it, and the model lists what the draft shows the prompt
  leaves out, round after round, until a round finds nothing new.
- **Enrichment** works on the answers. Several models, used more than once, each
  get the best answer so far and how it measured, and a test suite says which
  answer is better, since writing that suite takes less intelligence than
  solving the problem. `--score` counts how many of its checks pass, so nearer
  beats further before anything passes in full; a hidden test, `--holdout`,
  keeps the models from fitting their code to the test they are shown.

**Enrichment is not voting.** It picks an answer on what a test showed, not on how
many models like it: one answer that passes beats ten that agree and fail.
Without a test Lenin can only let the models vote, and says that nothing it
picked that way was shown to work.

`--method` decides how the answers build on each other:

| Method | What each model is shown | When it stops |
|---|---|---|
| `rounds` (default) | the best from the cycles before this one: the models of a cycle work independently | after `--cycles` |
| `chain` | the best so far, the model just before it included: each improves on the last | after `--cycles` |
| `funnel` | cycle 1 as `rounds`, wide; after it as `chain`, deep, from the best of cycle 1 | after `--cycles` |
| `enrich` | as `chain`, and it needs a test or a suite | when `--patience` cycles in a row bring nothing better; if the best still fails, it refines the prompt once more first |

```bash
ussr src/lenin/lenin.su --models models.conf --refine 3 --task "it supports bold text" \
     --method enrich --cycles 10 --score "python suite.py {file}" --ext .py "make a text editor"
```

You give it:

- the prompt, and any sub-tasks of it you know
- the centrifuge: models from different developers, in a file that names the
  environment variables their keys are in, never the keys
- a test that says whether an answer works, or a suite that says how much of it
  works, and a hidden test if you like
- the criterion among answers that pass (size or speed), the method, the cycles
  and the output directory
- if you have one, a classic solution to measure against

You get the best of what the models gave, by your test, in `best<ext>`, and
`report.md` with every answer and its numbers. Every run also adds to a record
that `--stats` reads: which model passes most often, whether later cycles win,
which method does better, and how often anything beats your baseline.
`--target` and `--budget` stop a run sooner.

What it does and does not show:

- An answer that fails the test cannot win. That part is measured, not a model's
  opinion. What refining finds missing *is* a model's opinion: `tasks.md` lists
  it for you to read
- Best means best by the test you wrote. With a weak test the winner is whatever
  gets past it: given the answer `assert 2+3==5` to a task of printing a sum, and
  a test that only looks at the exit status, Lenin picks it for its size
- With a baseline, the report says whether the winner beat that classic solution
  on that one task
- Whether this adds up to better than classical software is not shown yet. So
  far Lenin has run against canned models only, to test Lenin itself.
  `src/lenin/examples/wordcount` is the first benchmark, waiting for real models
  and real keys

Lenin runs on a hosted `ussr`, and in Moscow on its `/bin/ussr`: OpenSSL for the
models' HTTPS, and `posix_spawn` to run each test as a program, Moscow having no
shell.

## The eightfold path main USSR tracks

The project now has eight main tracks(approved ways of using), with the Moscow OS kernel underneath:

1. The ROUND stack forum: Ryazan, Ukraine, Novgorod, Omsk and Dubna
2. The Kremlin GUI desktop and its apps, with the USSR shell
3. Lenin, the neuroslop code refining and enrichment AI agent
4. Making moscow self sufficient able to build new version of itself with it's own tools 
5. Deep network stack services(SSHD, FTPD, DNS and more) whole that network OS must have
6. Switching to USSR from other OS
7. Operating KGB markdown knowledge base
8. The eighth path that I do not know but that is good(Release engineering by ChatGPT version)

## The project is complete

With usa the second wave is done and USSR is complete. Its programs:

- ussr/ussr.exe - the USSR programming language and shell
- russia.su - bootstrapped USSR interpreter, written in USSR
- moscow.su - amd64 kernel: the NASM USSR runtime runs russia.su as its shell on a Belarus root (`make -f moscow.mk`)
- lenin.su - the USSR brain center neuroslop refining and enrichment agent
- ukraine.su - HTTP server and web framework
- kiev.su - the USSR startup configuration file
- belarus.su - the USSR file system: per-file B+ tree block maps
- china.su - native command-line tools for moscow
- usa.su - C compiler to `.ru` bytecode
- library (`src/libs`) - the USSR standard library: io, math, bytes, strings, vectors
- kaliningrad.su(kal.su) - the SSH client
- ural.su - USSR package manager
- petersburg - OpenGL GUI widgets, dialogs, events and layout
- Mbl.su - vi-like console text editor
- Mbltishi.su - terminal window of the desktop (on Moscow)
- tver.su - GUI two-panel file manager
- tula.su - GUI 2D CAD with DXF
- klin.su - GUI calculator: casual, scientific and programmer modes
- ryazan.su - TLS and HTTPS on Schannel or OpenSSL
- kazan.su - web browser
- ver.su - distributed version control with Dubna KV ([Ver](src/ver/README.md))
- tatarstan.su - GUI plain text mail client
- kremlin.su - GUI full-screen desktop on ~/kremlin
- novgorod.su - anonymous HTTPS image forum (ROUND stack)
- dubna.su - PostgreSQL client (ROUND stack)
- omsk.su - image thumbnails: PNG and baseline JPEG in pure USSR (ROUND stack)
- siberia.su - GUI spreadsheet
- novosibirsk.su - GUI document editor
- kgb.su - Knowledge Giga Base, fact-oriented Markdown knowledge base
- stalin.su - GPT/MBR partition editor
- sochi.su - three-player Preferans over UDP
- install.su - the moscow OS installer: `install(_):` puts USSR on a disk of its own

This file is my personal devlog if you need user manual or more USSR design documents check the docs folder
If you want to add 3rd party USSR package project create a repo then add the box.uno then pack and upload it 
to the trusted mountain(ftp server) using ural 

I am far beyond postneuroslopware coder now I owned the WHOLE LOOP and found literally nothingness in the end on the other side
dreadful emptiness the machine asking for the next prompt the guy with dozens anime-avatar accounts is following me
AI is like a plastic cheap ubiquitous thing that wins the entire world 

Enough sentiments neuroslop is just a feature of the epoch I've got literally Ural mountains of it 

Take it or leave it(or push MOAR if you got it too)
If you are fine with the idea of refining and enrichment(or even researching) 
mass produced neuroslopware bring your model and get in too

Personally I believe the mass produced refined and enriched neuroslop is better than classical software
Cheaper faster less bugs per lines less requirement for programmer etc..
By classical software I mean a guy who sits 25-50 years in room in row improving some open source component
with end goal to get monopoly/dictatorship on it even it's technically stay open source
So in reality it needs 10.000 tons of highly enriched neuroslop not the code from eg. Linus Torvalds
Bill Gates or Richard Hipp

Now the whole thing asking me to become the kernel developer Will do anyway it's asking for it

If you think you are the better just do it talk is cheap

Moscow kernel is not Unix GNU/Linux POSIX Windows or *BSD 
It's designed specifically to work in heavy AI environment
It can be called quasi-pseudo WINnix but it's authors do not share this thought
Also it is full ultra monolith construction there is no difference between world ports/packages and kernel
first party and third party

Kernel also offers builtin KHV service(Kernel HyperVisor)
ЯГА — Ядерный Гипервизор Автоматический
It performs x86 virtualization when kernel ran bare metal

## Neuroslop and Dunning-Kruger effect
The point against

In short neuroslop is wrong cannot realize it's own incompetence and continue with more neuroslop

In fact each next iteration(version) is better than previous because it realize and learns on errors

It's AI not artificial spread idiot effect

## Stats

```
    1189 text files.
     654 unique files.
     597 files ignored.

github.com/AlDanial/cloc v 2.06  T=2.41 s (271.1 files/s, 59137.1 lines/s)
---------------------------------------------------------------------------------------
Language                             files          blank        comment           code
---------------------------------------------------------------------------------------
C                                       63           7014           3302          57179
Markdown                               279           4346              0          22316
PHP                                     14            328              0          11270
Assembly                                 3            345            481           9127
Text                                   134            492              0           6627
C/C++ Header                            73            669           1191           4704
Python                                  14            350            311           3532
Fortran 77                               7             45              8           1868
Bourne Shell                            17            150            237           1444
make                                     6            163            119           1007
yacc                                     1            101             32            790
YAML                                     4             57             44            375
JavaScript                               2             42             33            304
CSS                                      1             10              1            222
lex                                      1             54              4            218
JSON                                    14              0              0            212
XML                                      2              0              3             74
DOS Batch                                4              6             18             68
m4                                       1              1              0             64
vim script                               2             16             46             63
CMake                                    1             11              1             53
Scheme                                   4              8              5             51
Pascal                                   1             40            879             47
SQL                                      1              6              0             39
WiX source                               1              6              0             38
Linker Script                            1              0              2             12
Windows Module Definition                1              0              0              4
Windows Resource File                    2              0              0              3
---------------------------------------------------------------------------------------
SUM:                                   654          14260           6717         121711
---------------------------------------------------------------------------------------


    1189 text files.
    1037 unique files.
     868 files ignored.

github.com/AlDanial/cloc v 2.06  T=1.06 s (362.5 files/s, 147767.7 lines/s)
-------------------------------------------------------------------------------
Language                     files          blank        comment           code
-------------------------------------------------------------------------------
USSR                           383           6273           8255         141602
-------------------------------------------------------------------------------
SUM:                           383           6273           8255         141602
-------------------------------------------------------------------------------
```

It's clean repository checkout

On building machine counting intermediate library code build artifacts it's over 
**~3 million lines** Claude is unstoppable Timestamp: 2026-11-19

What it tell us? Owning the single command control language is not enough
to build real ultra monolith you should else do C Assembler and a bit of script

[USSR.iso with Moscow kernel now runs in VBox QEMU bochs and bare metal too](https://www.youtube.com/watch?v=lWRSnVPCL1c)


P.S. СССР Средство Создания Совершенных Разработок
