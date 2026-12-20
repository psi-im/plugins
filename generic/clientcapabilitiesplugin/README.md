# Client Capabilities

Enable **Client Capabilities** in the plugin settings. Open a contact's Advanced
menu or a current MUC occupant's Plugins menu and choose **Client capabilities**.
Choose a full JID/resource, search by feature name, XEP number or namespace, and
copy selected namespaces or open the corresponding XEP.

The dialog is a snapshot of the account's existing verified capabilities cache.
It sends no disco requests. Close and reopen it to inspect the latest cached
information. An unknown namespace remains visible and copyable; missing cache
information is distinct from a known empty list. Labels are descriptive, not a
claim of XEP compliance, and the local catalogue is deliberately non-exhaustive.

The plugin needs the optional ContactCapabilitiesAccessor and
MucOccupantMenuAccessor interfaces. It cannot enable on an old host without the
capabilities accessor; CMake skips it when building with an older SDK.
