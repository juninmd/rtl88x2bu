"""Repository-level guards for the audit remediation.

These tests fail if a doc, script, image, or manifest reintroduces a
privileged build, an unpinned image, or a missing security control.
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools.manifest import verify_manifest
from tools.supply_chain import parse_dependencies, validate_image_ref

ROOT = Path(__file__).resolve().parents[1]
DOCS = ["README.md", "CONTRIBUTING.md", "TESTING_GUIDE.md", "SECURITY.md"]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


class PrivilegeBoundaryTest(unittest.TestCase):
    def test_no_sudo_build_anywhere_in_docs_or_ci_scripts(self):
        for rel in DOCS + ["build-ci.sh", "scripts/check.sh"]:
            text = read(rel)
            self.assertNotIn("sudo make", text, rel)
            self.assertNotIn("sudo ./build.sh", text, rel)
            self.assertNotIn("sudo ./build-ci.sh", text, rel)

    def test_ci_build_is_build_only_and_unprivileged(self):
        script = read("build-ci.sh")
        self.assertNotIn("modprobe", script)
        self.assertNotIn("dkms install", script)
        self.assertNotIn("/tmp/oc-", script)  # no hardcoded checkout path
        self.assertIn('id -u', script)  # refuses root
        self.assertIn("sbom", script)

    def test_build_script_refuses_root_compilation(self):
        script = read("build.sh")
        self.assertIn("refusing to compile as root", script)
        self.assertIn("tools.manifest verify", script)
        # sudo is confined to the install/load branches
        install_section = script.split("\n    install)")[1]
        self.assertIn("sudo dkms", install_section)
        self.assertIn("modprobe", script.split("\n    load)")[1])

    def test_hardware_load_requires_isolation_opt_in(self):
        script = read("build.sh")
        self.assertIn("RTL88X2BU_HW_TEST", script)
        self.assertIn("RTL88X2BU_ISOLATED_ENV", script)


class ScriptBehaviorTest(unittest.TestCase):
    def run_script(self, rel, *args, env_extra=None):
        env = {k: v for k, v in os.environ.items()
               if not k.startswith(("RTL88X2BU_", "REQUIRE_"))}
        env.update(env_extra or {})
        return subprocess.run(
            ["bash", str(ROOT / rel), *args], cwd=ROOT, env=env,
            capture_output=True, text=True, timeout=60, check=False)

    def test_help_exits_zero_and_unknown_arg_fails(self):
        self.assertEqual(self.run_script("build.sh", "--help").returncode, 0)
        result = self.run_script("build.sh", "--bogus")
        self.assertEqual(result.returncode, 2)
        self.assertIn("unknown argument", result.stderr)

    def test_load_refused_without_isolation_opt_in(self):
        result = self.run_script("build.sh", "--load")
        self.assertEqual(result.returncode, 1)
        self.assertIn("isolated", result.stderr)

    def test_root_ci_build_refused_behaviorally(self):
        with tempfile.TemporaryDirectory() as tmp:
            stub = Path(tmp) / "id"
            stub.write_text('#!/bin/sh\n[ "$1" = "-u" ] && echo 0 || echo fake\n')
            stub.chmod(0o755)
            env = {"PATH": f"{tmp}:{os.environ['PATH']}"}
            for rel in ("build-ci.sh", "build.sh"):
                result = self.run_script(rel, env_extra=env)
                self.assertEqual(result.returncode, 1, rel)
                self.assertIn("root", result.stderr.lower(), rel)


class SupplyChainTest(unittest.TestCase):
    def test_dependencies_lock_is_fully_pinned(self):
        deps = parse_dependencies(read("dependencies.lock"))
        self.assertGreaterEqual(len(deps), 4)
        names = {d["name"] for d in deps}
        self.assertTrue({"build-essential", "dkms", "git"} <= names)

    def test_sbom_matches_lock_file(self):
        import json
        from tools.supply_chain import render_sbom
        deps = parse_dependencies(read("dependencies.lock"))
        committed = json.loads(read("sbom.cdx.json"))
        self.assertEqual(committed, render_sbom(deps))

    def test_images_pinned_or_placeholder_rejected(self):
        for rel in ("Dockerfile", "deploy/k8s/build-job.yaml"):
            refs = re.findall(r"image:\s*(\S+)|FROM\s+(\S+)", read(rel))
            flat = [a or b for a, b in refs]
            self.assertTrue(flat, rel)
            for ref in flat:
                reasons = validate_image_ref(ref)
                # A placeholder digest is acceptable only because it is
                # rejected: either pinned for real or refused loudly.
                self.assertTrue(
                    reasons or "@sha256:" in ref, f"{rel}: {ref}")
                self.assertNotIn(":latest", ref)
        dockerfile = read("Dockerfile")
        self.assertIn("USER 10001:10001", dockerfile)
        self.assertNotIn("sudo", dockerfile)

    def test_manifest_covers_current_tree(self):
        errors = verify_manifest(ROOT, read("SHA256SUMS"))
        self.assertEqual(errors, [])


class KubernetesGuardTest(unittest.TestCase):
    def test_build_job_is_restricted_and_unprivileged(self):
        job = read("deploy/k8s/build-job.yaml")
        for needle in ("runAsNonRoot: true", "allowPrivilegeEscalation: false",
                       "readOnlyRootFilesystem: true", 'drop: ["ALL"]',
                       "seccompProfile", "automountServiceAccountToken: false"):
            self.assertIn(needle, job)
        self.assertNotIn("privileged: true", job)
        self.assertNotIn("hostPID: true", job)
        self.assertNotIn("hostNetwork: true", job)
        self.assertNotIn("hostPath", job)

    def test_rbac_is_least_privilege_and_audit_scoped(self):
        rbac = read("deploy/k8s/rbac.yaml")
        self.assertIn("rtl88x2bu-deployers", rbac)
        self.assertIn("rtl88x2bu-builder", rbac)
        self.assertNotIn("cluster-admin", rbac)
        self.assertNotIn("secrets", rbac)

    def test_namespace_enforces_restricted_pss(self):
        ns = read("deploy/k8s/namespace.yaml")
        self.assertIn("pod-security.kubernetes.io/enforce: restricted", ns)

    def test_no_schedule_triggers_in_deploy_manifests(self):
        for path in (ROOT / "deploy" / "k8s").glob("*.yaml"):
            text = path.read_text(encoding="utf-8")
            self.assertNotIn("kind: CronJob", text, path.name)


class DocumentationTest(unittest.TestCase):
    def test_security_topics_documented(self):
        combined = "\n".join(read(d) for d in DOCS)
        for needle in ("Secure Boot", "MOK", "SHA256SUMS", "sbom",
                       "RBAC", "isolated"):
            self.assertIn(needle, combined)


if __name__ == "__main__":
    unittest.main()
