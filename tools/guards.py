"""Build/install guards and Secure Boot / signature inspection."""
import re

_DIGEST_RE = re.compile(r"@sha256:([0-9a-f]{64})$")
_PLACEHOLDER_CHARS = {"0", "f"}


def secure_boot_state(mokutil_output):
    text = (mokutil_output or "").lower()
    if "secureboot enabled" in text or "secureboot: enabled" in text:
        return "enabled"
    if "secureboot disabled" in text or "secureboot: disabled" in text:
        return "disabled"
    return "unknown"


def module_signed(modinfo_output):
    """True/False from modinfo text; None when the output is empty."""
    if not modinfo_output or not modinfo_output.strip():
        return None
    text = modinfo_output.lower()
    if "signer:" in text or "sig_hash:" in text:
        return True
    return False


def evaluate_build_guard(*, euid, mode, checksum_ok, hw_test=False,
                         isolated_env=False):
    """Return refusal reasons for a build/install/load action.

    Compilation never runs as root. Privileged install/load is allowed
    only after checksum verification. Hardware tests require an
    explicitly isolated environment.
    """
    reasons = []
    if mode not in {"build-only", "install", "load"}:
        reasons.append(f"unknown mode: {mode}")
        return reasons
    if mode == "build-only" and euid == 0:
        reasons.append("refusing to compile as root; build as an "
                       "unprivileged user (see SECURITY.md)")
    if mode in {"install", "load"} and not checksum_ok:
        reasons.append("refusing privileged install/load without a "
                       "passing SHA-256 manifest verification")
    if hw_test and not isolated_env:
        reasons.append("hardware tests require an isolated test "
                       "host/VM or dedicated node (see SECURITY.md)")
    return reasons


def validate_image_ref(ref):
    """Return refusal reasons unless ref is pinned by a real digest."""
    reasons = []
    if not ref or ref.endswith(":latest") or ":latest@" in ref:
        reasons.append("image must not use the floating 'latest' tag")
    match = _DIGEST_RE.search(ref or "")
    if not match:
        reasons.append("image must be pinned by @sha256:<digest>")
    else:
        digest = match.group(1)
        if len(set(digest)) == 1 and digest[0] in _PLACEHOLDER_CHARS:
            reasons.append("image digest is a placeholder; pin a real digest")
    return reasons
