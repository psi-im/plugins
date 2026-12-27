# Repository agent workflow

## Releases

- Before cutting a release, compare the candidate with the last published tag. Identify all plugins with behavior changes, including consumers of shared headers and changes carried over from a release that missed individual version bumps.
- Check each affected plugin's own `psiplugin.json` (sometimes under `src/`) and `changelog.txt`. Bump the individual version if needed and add a matching dated changelog entry before tagging. The bundle version does not update the versions displayed by Psi. Avoid double bumps for changes already covered and leave unaffected plugins alone.
- After explicit release authorization, verify the reviewed master commit, required CI and published locked dependencies. Create `release/<tag>` at that exact SHA (for example `release/1.6.3`), using GitHub branch creation if tag/dispatch APIs are unavailable.
- The create event starts `.github/workflows/release.yml`. The workflow builds the exact source, validates the complete Qt 6.12 SDK matrix and manifests, and creates the immutable tag only after validation.
- Do not push or retarget release branches or move existing tags. Retry a failed workflow only after diagnosing it. Manual release of an existing tag remains available via workflow_dispatch.
- A tag pushed by GITHUB_TOKEN does not trigger downstream tag-push workflows; use explicit dispatch when required. Verify the published assets before reporting completion.
- After verifying publication, check `psi-im/psi`'s `dependencies.lock.json`. Prepare a PR updating both `plugins.release_tag` and `plugins.commit` to the published tag and its resolved commit, verify dependency CI and report whether the pin is merged. Follow Psi's merge instructions.
