# OpenPGP Security follow-up

- [x] Keep separate legacy and OX protocol providers, with one shared inline OpenPGP settings page.
- [x] Reuse the key manager, defer keyring loading until first show, and expose optional Qt settings lifecycle/account-rebind slots without changing the provider vtable.
- [ ] Verify coordinated Psi host changes, account switching, Apply/Cancel and key operations in CI and the packaged application. Retain the standalone plugin options as a compatibility fallback.
