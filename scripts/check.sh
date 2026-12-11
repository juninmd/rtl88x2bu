#!/bin/bash
# Quality/security gate for local runs and the Kubernetes build Job.
# Unprivileged. External scanners (gitleaks, shellcheck, trivy/grype)
# warn when absent unless REQUIRE_EXTERNAL_SCANNERS=1.
set -euo pipefail

cd "$(dirname "$0")/.."

echo "==> Source integrity"
./verify.sh

echo "==> Dependency pinning"
python3 -m tools.supply_chain check-deps dependencies.lock

echo "==> SBOM is up to date"
TMP_SBOM="$(mktemp)"
trap 'rm -f "$TMP_SBOM"' EXIT
python3 -m tools.supply_chain sbom --output "$TMP_SBOM"
diff -u sbom.cdx.json "$TMP_SBOM"

echo "==> Unit tests"
python3 -m unittest discover -s tests -v

echo "==> Forbidden privileged-build patterns in docs/scripts"
if grep -RnE 'sudo (make|\./build\.sh|\./build-ci\.sh)' \
        README.md CONTRIBUTING.md TESTING_GUIDE.md SECURITY.md \
        build-ci.sh; then
    echo "error: forbidden sudo build pattern found" >&2
    exit 1
fi

OPTIONAL_FAILED=0
run_optional() {
    label="$1"; shift
    echo "==> $label"
    if command -v "$1" >/dev/null 2>&1; then
        if ! "$@"; then
            OPTIONAL_FAILED=1
        fi
    elif [ "${REQUIRE_EXTERNAL_SCANNERS:-0}" = "1" ]; then
        echo "error: required scanner missing: $1" >&2
        OPTIONAL_FAILED=1
    else
        echo "warning: $1 not installed; skipping $label" >&2
    fi
}

run_optional "Secret scan (gitleaks)" \
    gitleaks protect --config .gitleaks.toml --verbose
run_optional "Shell lint (shellcheck)" \
    shellcheck build.sh build-ci.sh verify.sh scripts/check.sh
if command -v trivy >/dev/null 2>&1; then
    echo "==> Vulnerability scan (trivy, SBOM)"
    trivy fs --input sbom.cdx.json --format sarif --output trivy.sarif . \
        || OPTIONAL_FAILED=1
elif command -v grype >/dev/null 2>&1; then
    echo "==> Vulnerability scan (grype, SBOM)"
    grype "sbom:sbom.cdx.json" || OPTIONAL_FAILED=1
elif [ "${REQUIRE_EXTERNAL_SCANNERS:-0}" = "1" ]; then
    echo "error: required vulnerability scanner missing (trivy/grype)" >&2
    OPTIONAL_FAILED=1
else
    echo "warning: no vulnerability scanner (trivy/grype); skipping scan" >&2
fi

if [ "$OPTIONAL_FAILED" -ne 0 ]; then
    echo "error: one or more quality/security gates failed" >&2
    exit 1
fi
echo "All checks passed"
