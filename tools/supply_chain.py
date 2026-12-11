"""Dependency pinning, SBOM rendering, and build/install guards."""
import json
import re

from tools.guards import (  # noqa: F401  (re-exported)
    evaluate_build_guard, module_signed, secure_boot_state,
    validate_image_ref,
)
import subprocess
import sys
from pathlib import Path

_NAME_RE = re.compile(r"^[a-z0-9][a-z0-9+.\-]*$")
_SPEC_RE = re.compile(r"^(>=|<=|==|=|>|<)?([0-9][A-Za-z0-9.+\-:~]*)$")


def parse_dependencies(text):
    """Parse dependencies.lock (name<TAB>spec<TAB>ecosystem).

    Floating specs (`latest`, `*`, empty) are rejected: every build
    dependency must carry an exact version or a bounded operator spec.
    """
    deps, errors = [], []
    for lineno, line in enumerate(text.splitlines(), start=1):
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        fields = stripped.split()
        if len(fields) < 2:
            errors.append(f"line {lineno}: expected name and version spec")
            continue
        name, spec = fields[0], fields[1]
        ecosystem = fields[2] if len(fields) > 2 else "debian"
        if not _NAME_RE.match(name):
            errors.append(f"line {lineno}: invalid package name: {name}")
        elif spec.lower() == "latest" or spec in {"*", ""}:
            errors.append(f"line {lineno}: unpinned dependency: {name}")
        elif not _SPEC_RE.match(spec):
            errors.append(f"line {lineno}: invalid version spec: {spec}")
        else:
            deps.append({"name": name, "spec": spec, "ecosystem": ecosystem})
    if errors:
        raise ValueError("\n".join(errors))
    names = [dep["name"] for dep in deps]
    if len(names) != len(set(names)):
        raise ValueError("duplicate dependency entries")
    return deps


def _is_exact(spec):
    return bool(spec) and spec[0].isdigit()


def render_sbom(deps):
    """Render a deterministic CycloneDX 1.5 SBOM (no timestamps)."""
    components = []
    for dep in sorted(deps, key=lambda item: item["name"]):
        component = {
            "type": "library",
            "name": dep["name"],
            "version": dep["spec"],
            "properties": [{"name": "versionSpec", "value": dep["spec"]}],
        }
        if _is_exact(dep["spec"]):
            component["purl"] = (
                f"pkg:deb/debian/{dep['name']}@{dep['spec']}"
            )
        components.append(component)
    return {
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "metadata": {
            "component": {
                "type": "application",
                "name": "rtl88x2bu",
                "bom-ref": "rtl88x2bu",
            }
        },
        "components": components,
    }


def installed_versions(names):
    """Query dpkg for exact installed versions (build-host SBOM)."""
    result = subprocess.run(
        ["dpkg-query", "-W", "-f=${Package}\t${Version}\n", *names],
        capture_output=True, text=True, timeout=60, check=False,
    )
    found = {}
    for line in result.stdout.splitlines():
        if "\t" in line:
            name, version = line.split("\t", 1)
            found[name.strip()] = version.strip()
    return found


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv or argv[0] not in {"sbom", "check-deps"}:
        print("usage: python3 -m tools.supply_chain "
              "{sbom|check-deps} [--deps FILE] [--output FILE] [--installed]",
              file=sys.stderr)
        return 2
    deps_path = Path("dependencies.lock")
    output_path, use_installed = None, False
    index = 1
    while index < len(argv):
        flag = argv[index]
        if flag == "--deps" and index + 1 < len(argv):
            deps_path = Path(argv[index + 1]); index += 2
        elif flag == "--output" and index + 1 < len(argv):
            output_path = Path(argv[index + 1]); index += 2
        elif flag == "--installed":
            use_installed = True; index += 1
        elif not flag.startswith("-"):
            deps_path = Path(flag); index += 1
        else:
            print(f"error: unknown argument {flag}", file=sys.stderr)
            return 2
    try:
        deps = parse_dependencies(deps_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    if argv[0] == "check-deps":
        print(f"OK: {len(deps)} pinned dependencies")
        return 0
    if use_installed:
        versions = installed_versions([d["name"] for d in deps])
        deps = [{**d, "spec": versions.get(d["name"], d["spec"])}
                for d in deps]
        missing = [d["name"] for d in deps if d["name"] not in versions]
        for name in missing:
            print(f"warning: {name} not installed; using lock spec",
                  file=sys.stderr)
    payload = json.dumps(render_sbom(deps), indent=2, sort_keys=True) + "\n"
    if output_path:
        output_path.write_text(payload, encoding="utf-8")
    else:
        sys.stdout.write(payload)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
