# Kazan

Kazan is USSR's static web browser. Ryazan handles HTTP and TLS. Kazan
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
Required file inputs, select menus, and JavaScript-driven controls are
outside this version's scope.

Kazan displays static UTF-8 HTML, XHTML, and plain text. HTML wraps to
the canvas width and long plain-text lines can scroll horizontally. Basic
embedded CSS supports simple block-element selectors and inline
`color`/`font-size` declarations, plus `body` `column-count` values from
one to four. JavaScript and WebAssembly are outside Kazan's static renderer.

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

Click **Downloads** on the toolbar to see this session's files, their
status, bytes received, total size when the server provides it, and
current transfer speed. You can continue browsing while a download runs.
An interrupted transfer is marked as failed and its partial file is
removed.

To check fetch and HTML parsing from the terminal:

    ./ussr src/kazan/kazan.su --dump https://example.org/
    ./ussr tests/kazan_html.su
