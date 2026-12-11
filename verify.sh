#!/bin/bash
# Verify the source tree against SHA256SUMS. Run before any privileged
# install/load step. Exits non-zero on any mismatch, missing, or
# unlisted file.
set -euo pipefail
cd "$(dirname "$0")"
exec python3 -m tools.manifest verify "$@"
