"""SHA-256 source manifest: generate and verify the shipped tree.

The manifest is the integrity anchor checked before any privileged
install/load step. Verification is strict: a missing file, a hash
mismatch, or an unlisted (added) file all fail.
"""
import hashlib
import re
import sys
from pathlib import Path

MANIFEST_NAME = "SHA256SUMS"
EXCLUDED_DIRS = {".git", "__pycache__", ".pytest_cache"}
EXCLUDED_SUFFIXES = {".ko", ".o", ".mod", ".cmd", ".pyc"}
EXCLUDED_NAMES = {MANIFEST_NAME, "Module.symvers", "modules.order"}
_LINE_RE = re.compile(r"^([0-9a-f]{64})  (.+)$")
_DKMS_RE = re.compile(r'^([A-Z_]+)="([^"]*)"', re.MULTILINE)


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def is_excluded(relative):
    parts = Path(relative).parts
    if any(part in EXCLUDED_DIRS for part in parts):
        return True
    if parts[-1] in EXCLUDED_NAMES:
        return True
    return Path(relative).suffix in EXCLUDED_SUFFIXES


def iter_source_files(root):
    root = Path(root)
    files = []
    for path in sorted(root.rglob("*")):
        if not path.is_file() or path.is_symlink():
            continue
        relative = path.relative_to(root).as_posix()
        if not is_excluded(relative):
            files.append(relative)
    return files


def generate_manifest(root):
    root = Path(root)
    lines = [
        f"{sha256_file(root / rel)}  {rel}" for rel in iter_source_files(root)
    ]
    return "\n".join(lines) + ("\n" if lines else "")


def _validate_entry_path(relative):
    if Path(relative).is_absolute() or relative.startswith("./"):
        return "absolute or prefixed path not allowed"
    if ".." in Path(relative).parts or "\\" in relative:
        return "path traversal not allowed"
    if is_excluded(relative):
        return "excluded file must not be listed"
    return None


def parse_manifest(text):
    """Return (entries, errors); entries maps relative path to sha256."""
    entries, errors = {}, []
    for lineno, line in enumerate(text.splitlines(), start=1):
        if not line.strip():
            continue
        match = _LINE_RE.match(line)
        if not match:
            errors.append(f"line {lineno}: malformed manifest entry")
            continue
        digest, relative = match.groups()
        problem = _validate_entry_path(relative)
        if problem:
            errors.append(f"line {lineno}: {relative}: {problem}")
        elif relative in entries:
            errors.append(f"line {lineno}: duplicate entry {relative}")
        else:
            entries[relative] = digest
    return entries, errors


def verify_manifest(root, manifest_text):
    """Return a list of integrity errors (empty means the tree is intact)."""
    root = Path(root).resolve()
    entries, errors = parse_manifest(manifest_text)
    for relative, digest in entries.items():
        target = (root / relative).resolve()
        if root not in target.parents and target != root:
            errors.append(f"{relative}: escapes source root")
            continue
        if not target.is_file():
            errors.append(f"{relative}: missing")
        elif sha256_file(target) != digest:
            errors.append(f"{relative}: checksum mismatch")
    for relative in iter_source_files(root):
        if relative not in entries:
            errors.append(f"{relative}: unlisted file")
    return errors


def parse_dkms_conf(text):
    return dict(_DKMS_RE.findall(text))


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv or argv[0] not in {"generate", "verify"}:
        print("usage: python3 -m tools.manifest {generate|verify} [root]",
              file=sys.stderr)
        return 2
    root = Path(argv[1]) if len(argv) > 1 else Path.cwd()
    if argv[0] == "generate":
        sys.stdout.write(generate_manifest(root))
        return 0
    manifest = root / MANIFEST_NAME
    if not manifest.is_file():
        print(f"error: {MANIFEST_NAME} not found; refusing to proceed",
              file=sys.stderr)
        return 2
    errors = verify_manifest(root, manifest.read_text(encoding="utf-8"))
    if errors:
        for error in errors:
            print(f"error: {error}", file=sys.stderr)
        return 1
    print(f"OK: {MANIFEST_NAME} verified ({len(iter_source_files(root))} files)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
