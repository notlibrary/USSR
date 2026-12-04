# Tatarstan Mail

Tatarstan is a plain-text mail client for USSR. The left pane lists your
accounts and the selected account's folders. The upper right groups
subjects by conversation. Select a message to read it in the lower
right. Use the mouse wheel or scrollbar tracks to scroll each pane.

Run from the USSR checkout with a current Petersburg-enabled runtime
and Ryazan TLS support:

    ./ussr src/tatarstan/tatarstan.su

Use the Windows ussr.exe or the Ubuntu build commands in the
[Kazan README](../kazan/README.md). Tatarstan requires Petersburg's
multiline and masked textbox modes.

Select **Add account** and enter your email, the server login if it
differs from your email, and the IMAP and SMTP server names. IMAP uses
implicit TLS and defaults to port 993. SMTP defaults to implicit TLS
on port 465. Use host:587 for STARTTLS. Use an app password if your
provider supports password-based mail clients that way.

Accounts are remembered in .tatarstan-accounts.json in your profile.
Passwords stay in memory. After restarting, select an account and
re-enter its password in the account window.

**New message** and **Reply** open a separate window with a multiline
editor. **Send** submits to one recipient through the selected account.
**Refresh** reloads the folders and the latest 25 messages in the active
folder. Each preview reads up to 64 KiB. Tatarstan displays plain-text
MIME parts, including common UTF-8 encodings. It leaves read flags
untouched. This version supports password authentication and plain-text
messages. OAuth, attachments, and saving a sent copy to IMAP are outside
its scope.
