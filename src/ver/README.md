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

## Native Ver commands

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
HTTP(S) endpoint. Ver peers use a separate format and protocol.

## Git repositories

Use an HTTP(S) URL ending in `.git` to select Git Smart HTTP. For a Git
endpoint without the suffix use `clone --git URL [directory]`. The public
USSR repository can be cloned without credentials.

```ussr
ver(_): "clone https://github.com/notlibrary/USSR.git"
```

Change into `USSR` before running the remaining commands. In Moscow use
`run(_): "cd" "USSR"`. Set the identity in the environment of the process
running Ver. Use a fork you can write to if you want to publish changes.

```ussr
setenv(_): "GIT_AUTHOR_NAME" "Ada Example"
setenv(_): "GIT_AUTHOR_EMAIL" "ada@example.org"
ver(_): "pull"
ver(_): "branch docs/ver"
ver(_): "switch docs/ver"
# Edit README.md, then stage exactly the version you want to publish.
ver(_): "add README.md"
ver(_): "diff --cached"
ver(_): "commit -m 'Document Ver'"
ver(_): "push"
```

For private reads or authenticated pushes, supply a token through
`VER_TOKEN` and set `VER_REMOTE` to the **exact HTTPS clone URL**.
Use a token scoped to the repository with read access for clone/pull
or write access for push. `VER_GIT_USER` defaults to `x-access-token`.
Keep secrets out of URLs, scripts and command history. Ver sends Basic
authentication only for that HTTPS origin and follows no redirects.
Plain HTTP is suitable for a trusted local test server.

### What travels over the wire

- Ver talks directly to Git upload-pack and receive-pack using Ryazan.
  The Git executable is only needed by the interoperability tests.
- Clone follows the default branch and downloads its full ancestry,
  including merge parents. An empty remote starts on `main`. Git log
  displays first-parent IDs and subjects. Local commits use the staged
  bytes and the supplied identity for both author and committer.
- Pull and push operate on the current branch at the cloned URL. Pull
  checks the working files before checkout. Push sends the advertised
  old ID with the proposed update and requires the server to confirm it.
  A missing branch can be created by pushing. Divergent histories stop
  without a merge or force push.
- The working directory contains `.ver/repo.kv`. Run Ver commands there.
  To use the Git CLI, clone the same remote into another directory.
  Dubna stores canonical Git commits and trees under `git/<sha1>`,
  references shared Ver blobs for file data, and remembers remote tips
  under `git/origin/<branch>`. No SQL or Git installation is required.

### Compatibility limits

The client supports SHA-1 repositories, Smart HTTP v0 and pack versions
2 and 3 with offset and reference deltas. It buffers transfers. Limits
are 32 MiB per response, 16 MiB per object, 100,000 incoming objects,
64 levels of delta dependencies and 128 MiB for decoded data including
delta instructions and their results. Outbound packs use stored DEFLATE
blocks, so an update can exceed the transfer limit even if Git could
compress it. Moscow's portable build is best suited to small projects.

Checkout supports regular files and directories. Existing executable
modes survive edits. POSIX hosts set the executable bit at checkout and
can stage new executables. Windows and Moscow preserve imported modes
in Git metadata. Symlinks, submodules, case collisions and unsafe paths
in the selected snapshot block checkout. SSH, tags, LFS transfers,
automatic merges, ignore rules and editing existing `.git` directories
are outside this implementation. Prefer explicit paths with `add`.

## Hosting a native Ver repository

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

## Native Ver storage and limits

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

Run `python3 src/ver/test_git.py -v` with Git installed for local Git
HTTP and HTTPS peers, including authenticated push, rejected updates,
merge history, binary files, corruption and divergence. Set
`VER_TEST_PORTABLE=1` to exercise the portable codecs used in Moscow.
Rebuild USSR before compiling Ver to pick up the host runtime extensions.
