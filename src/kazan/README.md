# Kazan

Kazan is USSR's web browser. Ryazan handles HTTP and TLS. Kazan
lays out HTML on a Petersburg canvas and uses Petersburg widgets for
form controls.

## Build on Ubuntu under WSL 2

On Windows, install Ubuntu 24.04 from PowerShell if needed:

    wsl --install -d Ubuntu-24.04

Open Ubuntu and run the following from the USSR checkout. The GUI needs
WSLg, which provides a display for Linux apps under WSL 2.

    sudo apt update
    sudo apt install build-essential flex bison pkg-config libglfw3-dev libgl1-mesa-dev libssl-dev fonts-dejavu-core
    make -f ussr-ubuntu.mk -j"$(nproc)" PETERSBURG_BUNDLE=1 RYAZAN_REQUIRE_TLS=1 ussr
    ./ussr src/kazan/kazan.su https://www.w3.org/

Build the runtime from the same checkout for clipboard, multiline, and
masked-password support. On native Windows, run
[build-kazan.cmd](build-kazan.cmd) from the x64 Native Tools Command Prompt
for VS 2022. The script builds from the checkout root, copies GLFW's DLL,
and launches Kazan. Set GLFW_DIR before running it if GLFW is installed
at a different path.
With an older runtime, Kazan opens the form with a single-line message
field and omits the password field.

## Browsing

Without a URL, Kazan opens the TPM forum. Use **New address** to clear
the address field, then type an HTTP or HTTPS URL and press Enter or
click **Go**. Hold Backspace to delete repeatedly. Drag within the address
field or use Shift+Left/Right to select part of the URL. Ctrl+A selects
the whole address, Ctrl+C copies, and Ctrl+X cuts the selection.

Use the mouse wheel, scrollbar tracks, or scrollbar
thumbs to move through the document. Drag across text to select it,
then press Ctrl+C or use **Copy selection**. Double-click a link to
follow it. Links use their page text with an underline. Headings use
six sizes. **Back** and **Reload** use the toolbar.

Double-click a **[Form]** row to open its native form editor. Kazan
supports text fields, multiline text areas, masked passwords, checkboxes,
hidden values, and submit and reset buttons. Press Enter in a text area
to start a new line. Kazan submits GET, URL-encoded POST, and multipart
POST with text fields. You can compose forum posts without attachments.
Required file inputs, select menus and scripted form submission are unsupported.

Kazan displays UTF-8 HTML, XHTML interpreted as HTML, and plain text.
HTML wraps to the canvas width. Long plain-text lines scroll horizontally.

## Try a scripted page

From the repository root, start a local server in one terminal and
run Kazan in another.

    python3 -m http.server 8080 --bind 127.0.0.1 --directory src/kazan

    ./ussr src/kazan/kazan.su http://127.0.0.1:8080/demo.html

The [demo](demo.html) displays a blue heading and green **WASM 42**.
Double-click **Run script**. Kazan changes the text to **Clicked** and
the page title to **Success** without fetching the page again.

## Browser engine

The engine runs entirely in USSR. The GUI and `--dump` use the same pipeline.

1. `dom.su` scans HTML byte by byte and builds a tree of elements, attributes
   and text. It handles quoted attributes, comments, common entities, raw
   script and style contents, implied document elements and some optional
   end tags. Nested template content stays inert. Unclosed script tags
   cannot run code from a truncated page. HTML recovery is partial.
   The parser limits input to 512 KiB, 24,000 scanning steps and 48 open nodes.
2. `assets.su` fetches up to eight same-origin stylesheets and classic
   scripts through Ryazan. External resources require the appropriate MIME
   type, identity encoding and a direct HTTP 200 response. The limits are
   64 KiB per stylesheet and 16 KiB per script.
3. `javascript.su` compiles up to 32 scripts in document order after parsing.
   Each script has its own locals. Use semicolons between statements.
   Supported expressions include strings, small integers, parentheses,
   `+`, `-`, `*` and initialized `const`, `let` and `var` declarations.
   Declare variables at script level. Assignments to `let` and `var` are
   supported. Braced `if` and `else` blocks can nest up to 16 levels.
   Conditions accept truth tests, negation, strict equality or inequality,
   and integer comparisons. Missing elements return `null`.
   Scripts can use `document.body`, `getElementById`, `querySelector`,
   `document.title`, `textContent`, `innerText`, `className` and writes to
   `style.color`, `style.backgroundColor`, `style.fontSize` and `style.display`.
   Unsupported syntax skips a script. Functions, loops, modules, timers,
   fetch and the general browser event API are unavailable.
4. `wasm.su` validates and interprets a restricted WebAssembly binary format.
   The compiler emits an exported `main() -> i32` and a table of values.
   The only import, `kazan.host`, takes two value handles and an operation
   number. It performs DOM operations and JavaScript arithmetic. The runtime
   also accepts a fixed import-free header. It supports i32 constants,
   locals including `local.tee`, drop, select, arithmetic, comparisons,
   AND, OR, XOR and empty-result `if`/`else` blocks. Validation checks
   both arms and stack heights before any host call. The runtime limits
   modules to 64 KiB, 64 locals, 256 operands and 32 nested blocks.
   It cannot load arbitrary Wasm applications. Page code has no
   USSR command interface.
5. `css.su` applies embedded, linked and inline styles using specificity,
   source order and `!important`. Selectors support tags, classes, IDs,
   `*`, compounds, groups, descendants, direct children and simple attribute
   tests like `[hidden]` and `[data-state="active"]`. Media filters support
   `screen`, `only screen` and `all`. Width queries are unsupported.
   Each layout pass allows 250,000 rule checks and matching declarations.
   Properties include named, hex and integer `rgb()` colors, solid
   backgrounds, font size (8–48 px), display
   (none, inline, block) and body column count (1–4).
6. `html.su` and `view.su` lay out selectable rows and draw them on
   Petersburg. Double-clicking a standalone button runs its `onclick`
   script and repeats style and layout on the updated tree. Style changes
   can split inline text into separate rows. Code in `pre` preserves line
   breaks and indentation. The initial `open` attribute controls the display
   of details and dialogs. Interactive disclosure controls, flexbox and grid
   are unsupported.

## Images

PNG, JPEG, and GIF display both inside pages and when opened directly.
Images fit the canvas or column width and show their alt text if they
cannot be displayed. GIFs display their first frame. Kazan accepts images
up to 4 MiB compressed and 4 megapixels decoded, with up to 32 inline
image URLs per page. HTTP attachments still go to Downloads.

Petersburg decodes these formats using the vendored `stb_image.h` v2.34
from commit `6b5799bae8a1fe3792691ef4b72ae26434c3e799`. Its license is in
the header. Build the runtime from the same checkout to enable image display.
Fragment scrolling is outside this version's scope. Document previews stop
after 512 KiB of source.

## Browsing history

Press **Ctrl+H** to open the history window. It lists visited pages
newest first. Double-click a URL to reopen it, or use the arrow keys
to select a URL and press Enter. Click **Clear History** at the top
left to delete the saved visits. The current page and its Back stack
stay available.

Kazan saves history across restarts in Dubna KV at
`~/.kazan/history.kv` (`%USERPROFILE%\.kazan\history.kv` on native
Windows). Downloads and inline page resources are excluded.
Each profile's history database supports one Kazan process at a time.

## Downloads

Open an HTTP or HTTPS file URL in the address bar or double-click its
link. Kazan saves HTTP attachments and file types it cannot display to
`~/Downloads` (`%USERPROFILE%\Downloads` on native Windows). If a filename
is taken, Kazan adds a number before the extension.

On a public GitHub Releases page, Kazan loads the release asset list
under **Assets**. Double-click the filename to download it. Kazan reads
only the download links from GitHub's same-origin asset fragment and
blocks HTTPS redirects to HTTP.

Click **Downloads** on the toolbar to see this session's files, their
status, bytes received, total size when the server provides it, and
current transfer speed. You can continue browsing while a download runs.
An interrupted transfer is marked as failed and its partial file is
removed.

To check fetch and HTML parsing from the terminal:

    ./ussr src/kazan/kazan.su --dump https://example.org/
    ./ussr tests/kazan_html.su

## Modern page regression tests

Run these commands from the repository root. The first runs in the default
suite. The second uses two local HTTP servers on ephemeral loopback ports
and needs Python 3. Set `USSR_BIN` to use a different runtime executable.

    ./ussr tests/kazan_modern.su
    python3 tests/kazan/test_http.py

The [dashboard](../../tests/kazan/dashboard.html) checks nested branches,
attribute selectors and repeated button updates. The
[guide](../../tests/kazan/guide.html) checks disclosure sections, code
samples and inert content. The tests also cover malformed modules,
unfinished scripts, external resources, redirects, MIME types and
cross-origin script rejection. They require no public network access.
