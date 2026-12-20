# Client Capabilities

Enable **Client Capabilities** in the plugin settings. Open a contact's Advanced
menu or a current MUC occupant's Plugins menu and choose **Client capabilities**.
Choose a full JID/resource, search by feature name, XEP number or namespace, and
copy selected namespaces or open the corresponding XEP.

The dialog uses the account's verified capabilities cache. Opening the dialog or
selecting a resource automatically requests discovery through the existing
CapsManager if the selected endpoint has advertised a verifiable capabilities
tuple which is not cached. **Refresh** rechecks that endpoint's current
announcement and requests discovery if necessary; it does not force a redundant
request for an already verified tuple. Iris coalesces pending requests. No
other resources or MUC occupants are queried in the background.

Results appear on the existing capabilities-change notification. If the
announcement changes while waiting, or no verified result has appeared after
30 seconds, the dialog stops waiting and enables Refresh again. The underlying
shared discovery is not cancelled. Unknown namespaces remain visible and
copyable; missing information is distinct from a known empty list. Labels are
descriptive, not a claim of XEP compliance, and the local catalogue is
deliberately non-exhaustive.

The plugin needs the optional ContactCapabilitiesAccessor and
MucOccupantMenuAccessor interfaces. It cannot enable on an old host without the
capabilities accessor; CMake skips it when building with an older SDK.
