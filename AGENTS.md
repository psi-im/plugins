# Repository agent workflow

## Releases

- After explicit release authorization, verify the reviewed master commit, required CI and published locked dependencies. Create `release/<tag>` at that exact SHA (for example `release/1.6.3`), using GitHub branch creation if tag/dispatch APIs are unavailable.
- The create event starts `.github/workflows/release.yml`. The workflow builds the exact source, validates the complete Qt 6.12 SDK matrix and manifests, and creates the immutable tag only after validation.
- Do not push or retarget release branches or move existing tags. Retry a failed workflow only after diagnosing it. Manual release of an existing tag remains available via workflow_dispatch.
- A tag pushed by GITHUB_TOKEN does not trigger downstream tag-push workflows; use explicit dispatch when required. Verify the published assets before reporting completion.
