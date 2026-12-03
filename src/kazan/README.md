# Kazan

Kazan is USSR's static web browser. Ryazan handles HTTP/1.1 and TLS,
Kazan reads HTML, and Petersburg displays the result in a native window.

From the repository root, with a USSR build that includes Petersburg and
Ryazan TLS:

    ussr src/kazan/kazan.su https://example.org/
    ussr src/kazan/kazan.su https://www.w3.org/

Without an argument, Kazan opens the TPM forum. Use **New address** to
clear the address field, then type an HTTP or HTTPS URL and press Enter
or click **Go**. Use the arrow keys to move through the document.
Double-click a link row or select it and press Enter to follow it.
**Back** returns to the previous page and **Reload** fetches the current
document again.

Kazan supports static UTF-8 HTML, XHTML and plain text. It lays out
headings, paragraphs, lists, link labels and image alt text as wrapped
rows. CSS layout, JavaScript, inline images, forms and fragment
scrolling are outside this version's scope. Document previews stop
after 512 KiB of source.

To exercise the same request and parser without a window:

    ussr src/kazan/kazan.su --dump https://example.org/
    ussr tests/kazan_html.su
