#!/bin/bash
# CI/Kubernetes build job entrypoint: BUILD ONLY, unprivileged.
# This script never installs via DKMS and never loads the module;
# installing/loading is a separate, verified host-admin step
# (./build.sh --install / --load). See SECURITY.md and deploy/k8s/.
set -euo pipefail

SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$SRC_DIR"

if [ "$(id -u)" -eq 0 ]; then
    echo "error: CI build must run unprivileged (runAsNonRoot)." >&2
    echo "Refusing to compile as root in the build container." >&2
    exit 1
fi

echo "==> Verifying source integrity (SHA256SUMS)"
python3 -m tools.manifest verify

echo "==> Checking pinned build dependencies"
python3 -m tools.supply_chain check-deps dependencies.lock

echo "==> Compiling (unprivileged)"
make -j"$(nproc 2>/dev/null || echo 1)"

test -n "$(echo ./*.ko)" || { echo "error: no .ko produced" >&2; exit 1; }

echo "==> Generating SBOM (sbom.cdx.json)"
if python3 -m tools.supply_chain sbom --installed \
        --output sbom.cdx.json 2>/dev/null; then
    echo "SBOM generated from installed packages"
else
    python3 -m tools.supply_chain sbom --output sbom.cdx.json
fi

echo "==> Artifact checksums"
sha256sum ./*.ko
echo "CI build completed successfully (build-only; nothing installed)"
