#!/usr/bin/env bash
# The consumer chooses the checkout location; the dependency lock chooses SHA.
set -euo pipefail
dest=$1
[[ "${PSI_API_PIN:?}" =~ ^[0-9a-f]{40}$ ]]
git init "$dest"
git -C "$dest" fetch --depth 1 https://github.com/psi-im/psi.git "$PSI_API_PIN"
git -C "$dest" checkout --detach FETCH_HEAD
test "$(git -C "$dest" rev-parse HEAD)" = "$PSI_API_PIN"
test -f "$dest/plugins/cmake/modules/variables.cmake"
test -f "$dest/plugins/include/applicationinfoaccessor.h"
