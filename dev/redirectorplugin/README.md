# Redirector (experimental)

Enable the plugin, select a source account, and enter a trusted destination JID
that you control. Leave the source unset to turn off redirection. The old
destination setting is retained, but upgrading does not enable forwarding
until a source is selected.

Incoming live direct text is copied to the destination, using the source
account for sending. A forwarded message contains its sender, a random reply
token, and the text. Use XEP-0461 Reply on that message, or send
`#token your reply` from the destination. Replies go to the original peer's
bare JID from the same source account. A full destination JID restricts
commands to that resource; a bare JID accepts replies from its resources.

The original message remains visible and logged according to Psi's preferences.
Protected messages require a configured encryption method for the destination,
and their replies must arrive encrypted and be sent with encryption to the
original peer. For body-only encryption, use the explicit #token command: the
outer XEP-0461 reply extension is not authenticated. The plugin does not
change trust or encryption preferences.
The host excludes MAM, carbons, offline replay, MUC, privacy hints, file shares,
message edits and protocol events. Nested XEP-0297 stanzas are deliberately
not copied: a body-only encryption provider could leave the original body
exposed in such a stanza.

Reply routes are in-memory and bounded (2048 recent forwarded messages).
They are lost on plugin disable, configuration change or restart. Sending is
asynchronous; the host returns a submission ID, not a delivery confirmation.
The plugin remains under `dev/` pending further real-world testing.
