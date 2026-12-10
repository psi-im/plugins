# OpenPGP RC follow-up

- [x] Cache the GnuPG availability probe for the lifetime of the process; retain fresh explicit diagnostics and check the real exit status. Regression exercises 135 repeated requests for working and failing executables.
- [x] Expose the shared OpenPGP/OX key manager from Security for the selected account; construct it on demand with explicit Apply/OK. Retain the existing standalone plugin dialog. Avoid rewriting unchanged gpg-agent TTL.
- [ ] Verify Qt5/Qt6 CI and live Security dialog/key operations in Psi; publish the next plugin release only after review.
- [ ] Review further per-contact key/trust UI and host-side multiple-plugin dialog lifetime separately.
