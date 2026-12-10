# Release packaging follow-up

- [x] Diagnose Windows packaging run 48647372126: QCA SDK download succeeded, but Git Bash lacked `unzip` (exit 127).
- [x] Use the already-required CMake archive extractor on all three packaging platforms, retaining SDK layout, Qt version and exact QCA tag/commit checks.
- [ ] Verify the new packaging matrix before merging. Preserve the original immutable release/1.6.5 request; if it cannot be retried successfully, use a new reviewed release version rather than moving the old request.
