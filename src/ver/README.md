# Ver

Ver is a distributed version control tool written in USSR for source trees,
including kernels and language implementations. Each clone has the complete
history of its branches. You can commit, inspect changes and switch branches
offline. The only repository storage is Dubna KV in `.ver/repo.kv`.

## Start a project

Run Ver from the root of the project. Moscow installs `/bin/ver.ru`.
In a hosted USSR program include `src/ver/ver.su` using a path relative
to your script. The command returns 0 on success and nonzero on failure.

```ussr
ver(_): "init"
ver(_): "add"
ver(_): "diff --cached"
ver(_): "commit -m 'First kernel build'"
ver(_): "branch scheduler"
ver(_): "switch scheduler"
```

The hosted CLI accepts either a single command string or separate arguments.
For example, compile from the USSR checkout on Ubuntu and work in a fresh
directory.

```sh
ussr="$PWD/ussr"
"$ussr" -c src/ver/ver.su /tmp/ver.ru
mkdir -p /tmp/ver-example/kernel
cd /tmp/ver-example/kernel
"$ussr" /tmp/ver.ru init
printf 'int boot(void) { return 0; }\n' > boot.c
"$ussr" /tmp/ver.ru add boot.c
"$ussr" /tmp/ver.ru commit -m "Initial boot"
cd ..
"$ussr" /tmp/ver.ru clone kernel peer
cd peer
printf '/* new entry */\n' >> boot.c
"$ussr" /tmp/ver.ru diff
"$ussr" /tmp/ver.ru add
"$ussr" /tmp/ver.ru commit
"$ussr" /tmp/ver.ru push
```

## Commands

| Command | Behavior |
| --- | --- |
| `init` | Create a repository with an empty `main` branch. |
| `init --bare` | Create a repository for hosting without checking out files. |
| `add [paths...]` | Stage current bytes and deletions under each relative path. An empty argument list or `.` scans the project, skipping `.ver` and `.git`. |
| `status` | List staged, modified, deleted and untracked paths. |
| `diff` | Compare the current branch tip with the working files for known paths. |
| `diff --cached` | Compare the tip with the staged files. |
| `diff --unstaged` | Compare staged content with the work tree. |
| `commit [-m message]` | Commit staged changes and print the commit ID. The default message is `commit`. |
| `log` | Print commit IDs, Unix times and messages, newest first. |
| `branch [name]` | List branches or create one at the current commit. |
| `switch name` | Check out an existing branch. Commit staged changes first. |
| `clone URL [directory]` | Copy all branches to an empty or new directory and remember the source. |
| `push [URL]` | Publish the current branch, creating it if needed. |
| `pull [URL]` | Advance the current branch and discover new branches. Other existing branch heads stay local. |

A successful push or pull with a URL remembers it as the new origin.
Use a directory, an absolute `file:///path/to/project` URL, or a Ver
HTTP(S) endpoint. The format and protocol are specific to Ver.
Git hosting URLs require a separate conversion.

## Network repositories

Compile `server.su` with `ussr -c src/ver/server.su /tmp/ver-server.ru`.
In an empty directory run `ussr /tmp/ver.ru init --bare`, then
`ussr /tmp/ver-server.ru 8787`. The Ukraine server listens on loopback
at `http://127.0.0.1:8787/repo`. By default anyone with access can fetch
and pushes are disabled. Set `VER_TOKEN` before starting the server to
require a shared token for both reads and writes. Clients set the same
`VER_TOKEN` and `VER_REMOTE` to the exact endpoint URL. Use only letters,
digits, dots, underscores, hyphens and tildes in the token.

```ussr
ver(_): "clone http://127.0.0.1:8787/repo kernel"
```

For a remote host run `ussr /tmp/ver-server.ru PORT HOST CERTIFICATE KEY`
with Ukraine's TLS credentials, and use HTTPS. Keep the repository private
to trusted collaborators. GET transfers all reachable history. POST sends
one branch with its full ancestry. The server accepts up to 16 MiB per push.
Transfers are buffered in memory. The server never checks out incoming files.

## Storage and limits

- `head`, `ref/<name>`, `stage` and `origin` store local state. A commit under
  `c/<sha256>` records its parent, timestamp, message and a sorted delta of
  paths mapped to file IDs or deletion markers.
- `b/<sha256>` identifies the canonical base64 content, including empty files
  and binary data. Small edits can reuse the previous file's common prefix
  and suffix, with up to 16 linked splices. Exchange expands these splices
  and verifies content hashes. Staged changes are never exported.
- Updates are fast-forward only. Divergence requires manual reconciliation.
  Text diffs show a single replacement hunk. There is no merge, patch
  application, garbage collection or ignore-file support yet.
- Use regular files and directories in a trusted work tree. USSR file APIs
  can follow symbolic links. Avoid links, junctions and special files.
  Executable bits, other permissions and empty directories are not tracked.
  Paths use forward slashes. Control characters, traversal, reserved device
  names and repository metadata paths are rejected.
- A directory lock serializes local commands. Checkout checks for conflicting
  edits before replacing files and backs them up under `.ver/lock` until
  the KV commit succeeds. Filesystem changes are not crash-atomic. After
  an interruption, ensure no Ver process is active and recover any backups
  before removing a stale lock. Failed operations can leave empty folders.

## Tests

From the USSR checkout run `python3 src/ver/test_ver.py -v`. Set
`USSR_BIN` to select a different runtime. The tests compile both programs,
use temporary repositories and run a loopback HTTP server.
