#!/bin/bash
# Build unprivileged by default. Privilege is escalated only around the
# DKMS install / module load steps, and only after SHA256SUMS verifies.
# See SECURITY.md.
set -euo pipefail

cd "$(dirname "$0")"

DRV_NAME=rtl88x2bu
MODE=build-only
KVER=""
JOBS="$(nproc 2>/dev/null || echo 1)"
SKIP_VERIFY=0

usage() {
    cat <<'EOF'
Usage: ./build.sh [--build-only|--install|--load] [--kernel KVER]
                  [--jobs N] [--skip-verify]

  (default)     Compile as the current unprivileged user. Refuses root.
  --install     Verify SHA256SUMS, then install via DKMS (sudo only for
                rsync/dkms). The build itself stays unprivileged.
  --load        Verify, then load the module (sudo modprobe) and check
                it appears in lsmod. Intended for isolated test hosts.
  --skip-verify Skip checksum verification (loudly warned; not for CI).
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --build-only) MODE=build-only ;;
        --install) MODE=install ;;
        --load) MODE=load ;;
        --kernel) KVER="${2:?--kernel needs a version}"; shift ;;
        --jobs) JOBS="${2:?--jobs needs a number}"; shift ;;
        --skip-verify) SKIP_VERIFY=1 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "error: unknown argument: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

VER="$(sed -En 's/^PACKAGE_VERSION="(.*)"/\1/p' dkms.conf)"
if ! printf '%s' "$VER" | grep -Eq '^[A-Za-z0-9][A-Za-z0-9._-]*$'; then
    echo "error: invalid PACKAGE_VERSION in dkms.conf: $VER" >&2
    exit 1
fi

verify_source() {
    if [ "$SKIP_VERIFY" -eq 1 ]; then
        echo "WARNING: --skip-verify given; integrity NOT checked" >&2
        return 0
    fi
    python3 -m tools.manifest verify
}

case "$MODE" in
    build-only)
        if [ "$(id -u)" -eq 0 ]; then
            echo "error: refusing to compile as root." >&2
            echo "Run as a regular user; use --install for the privileged" >&2
            echo "DKMS step. See SECURITY.md." >&2
            exit 1
        fi
        verify_source
        if [ -n "$KVER" ]; then
            make -j"$JOBS" KVER="$KVER"
        else
            make -j"$JOBS"
        fi
        sha256sum ./*.ko
        echo "Build OK (unprivileged). Next, on the target host:"
        echo "  ./build.sh --install && ./build.sh --load"
        ;;
    install)
        verify_source
        if command -v mokutil >/dev/null 2>&1 \
            && mokutil --sb-state 2>/dev/null | grep -qi enabled; then
            echo "note: Secure Boot is enabled; the module must be signed" >&2
            echo "and the MOK enrolled, or the kernel will refuse to load" >&2
            echo "it. See SECURITY.md (do not disable Secure Boot)." >&2
        fi
        sudo rsync -rh --exclude .git --exclude __pycache__ ./ \
            "/usr/src/${DRV_NAME}-${VER}/"
        sudo dkms add -m "$DRV_NAME" -v "$VER" 2>/dev/null \
            || true  # already added is fine
        sudo dkms build -m "$DRV_NAME" -v "$VER"
        sudo dkms install -m "$DRV_NAME" -v "$VER"
        echo "DKMS install OK. Load with: ./build.sh --load"
        ;;
    load)
        if [ "${RTL88X2BU_HW_TEST:-0}" != "1" ] \
            && [ "${RTL88X2BU_ISOLATED_ENV:-0}" != "1" ]; then
            echo "error: module load (hardware test) requires an isolated" >&2
            echo "test host/VM. Set RTL88X2BU_HW_TEST=1 and" >&2
            echo "RTL88X2BU_ISOLATED_ENV=1 only on a disposable test" >&2
            echo "machine -- never on production/shared hosts." >&2
            exit 1
        fi
        verify_source
        sudo modprobe 88x2bu
        lsmod | grep -q '^88x2bu' \
            || { echo "error: 88x2bu not loaded after modprobe" >&2; exit 1; }
        echo "Module 88x2bu loaded."
        ;;
esac
