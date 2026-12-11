import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools.supply_chain import (evaluate_build_guard, module_signed,
                                parse_dependencies, render_sbom,
                                secure_boot_state, validate_image_ref)


class ParseDependenciesTest(unittest.TestCase):
    def test_accepts_exact_and_bounded_specs(self):
        deps = parse_dependencies(
            "# comment\n"
            "build-essential\t>=12.9\tdebian\n"
            "dkms\t==3.0.11\tdebian\n"
            "git\t2.39.2\tdebian\n")
        self.assertEqual([d["name"] for d in deps],
                         ["build-essential", "dkms", "git"])
        self.assertEqual(deps[0]["ecosystem"], "debian")

    def test_default_ecosystem_is_debian(self):
        deps = parse_dependencies("git\t>=2.30\n")
        self.assertEqual(deps[0]["ecosystem"], "debian")

    def test_rejects_floating_specs(self):
        for text in ("git\tlatest\n", "git\t*\n", "git\n"):
            with self.assertRaises(ValueError, msg=text):
                parse_dependencies(text)

    def test_rejects_invalid_name_spec_and_duplicates(self):
        with self.assertRaises(ValueError):
            parse_dependencies("Bad Name\t1.0\n")
        with self.assertRaises(ValueError):
            parse_dependencies("git\tnot-a-version\n")
        with self.assertRaises(ValueError):
            parse_dependencies("git\t1.0\ngit\t2.0\n")


class SbomTest(unittest.TestCase):
    def test_render_is_deterministic_cyclonedx(self):
        deps = parse_dependencies("git\t2.39.2\nbuild-essential\t>=12.9\n")
        sbom = render_sbom(deps)
        self.assertEqual(sbom["bomFormat"], "CycloneDX")
        self.assertEqual(sbom["specVersion"], "1.5")
        self.assertNotIn("timestamp", str(sbom))
        names = [c["name"] for c in sbom["components"]]
        self.assertEqual(names, ["build-essential", "git"])  # sorted
        by_name = {c["name"]: c for c in sbom["components"]}
        self.assertEqual(
            by_name["git"]["purl"], "pkg:deb/debian/git@2.39.2")
        self.assertNotIn("purl", by_name["build-essential"])  # bounded spec
        self.assertEqual(by_name["build-essential"]["version"], ">=12.9")


class SecureBootAndSignatureTest(unittest.TestCase):
    def test_secure_boot_states(self):
        self.assertEqual(
            secure_boot_state("SecureBoot enabled\n"), "enabled")
        self.assertEqual(
            secure_boot_state("SecureBoot disabled\n"), "disabled")
        self.assertEqual(secure_boot_state(""), "unknown")
        self.assertEqual(secure_boot_state(None), "unknown")

    def test_module_signed(self):
        self.assertTrue(module_signed("signer: MOK\nsig_hash: tree\n"))
        self.assertFalse(module_signed("filename: 88x2bu.ko\n"))
        self.assertIsNone(module_signed(""))
        self.assertIsNone(module_signed(None))


class BuildGuardTest(unittest.TestCase):
    def test_unprivileged_build_allowed(self):
        self.assertEqual(evaluate_build_guard(
            euid=1000, mode="build-only", checksum_ok=True), [])

    def test_root_build_refused(self):
        reasons = evaluate_build_guard(
            euid=0, mode="build-only", checksum_ok=True)
        self.assertTrue(any("root" in r for r in reasons), reasons)

    def test_install_and_load_require_checksum(self):
        for mode in ("install", "load"):
            reasons = evaluate_build_guard(
                euid=1000, mode=mode, checksum_ok=False)
            self.assertTrue(reasons, mode)
            self.assertEqual(evaluate_build_guard(
                euid=0, mode=mode, checksum_ok=True), [])

    def test_hardware_test_requires_isolation(self):
        self.assertTrue(evaluate_build_guard(
            euid=1000, mode="build-only", checksum_ok=True,
            hw_test=True, isolated_env=False))
        self.assertEqual(evaluate_build_guard(
            euid=1000, mode="build-only", checksum_ok=True,
            hw_test=True, isolated_env=True), [])

    def test_unknown_mode_refused(self):
        self.assertTrue(evaluate_build_guard(
            euid=1000, mode="yolo", checksum_ok=True))


class ImageRefTest(unittest.TestCase):
    def test_pinned_digest_accepted(self):
        ref = "docker.io/library/debian:bookworm-slim@sha256:" + "ab" * 32
        self.assertEqual(validate_image_ref(ref), [])

    def test_latest_and_unpinned_rejected(self):
        for ref in ("debian:latest", "debian:bookworm-slim", "debian", "",
                    "debian:latest@sha256:" + "ab" * 32):
            self.assertTrue(validate_image_ref(ref), ref)

    def test_placeholder_digest_rejected(self):
        for digest in ("0" * 64, "f" * 64):
            self.assertTrue(
                validate_image_ref(f"debian@sha256:{digest}"), digest)


class CliTest(unittest.TestCase):
    def setUp(self):
        import tempfile
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "dependencies.lock").write_text(
            "git\t>=2.30\tdebian\n", encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def test_check_deps_and_sbom_via_main(self):
        import io
        import json
        from contextlib import redirect_stderr, redirect_stdout
        from tools.supply_chain import main
        with redirect_stdout(io.StringIO()):
            self.assertEqual(
                main(["check-deps", "--deps",
                      str(self.root / "dependencies.lock")]), 0)
        out_path = self.root / "sbom.json"
        self.assertEqual(
            main(["sbom", "--deps", str(self.root / "dependencies.lock"),
                  "--output", str(out_path)]), 0)
        payload = json.loads(out_path.read_text(encoding="utf-8"))
        self.assertEqual(payload["components"][0]["name"], "git")
        with redirect_stderr(io.StringIO()):
            self.assertEqual(main([]), 2)
            self.assertEqual(main(["sbom", "--wat"]), 2)
            self.assertEqual(main(["check-deps", "--deps",
                                   str(self.root / "nope.lock")]), 1)

    def test_sbom_positional_deps_and_missing_installed_warn(self):
        import io
        import json
        from contextlib import redirect_stderr, redirect_stdout
        from unittest import mock
        import tools.supply_chain as sc
        err = io.StringIO()
        with mock.patch.object(sc, "installed_versions", return_value={}), \
                redirect_stderr(err), redirect_stdout(io.StringIO()):
            self.assertEqual(
                sc.main(["check-deps",
                         str(self.root / "dependencies.lock")]), 0)
        out = io.StringIO()
        with mock.patch.object(sc, "installed_versions", return_value={}), \
                redirect_stderr(err), redirect_stdout(out):
            self.assertEqual(
                sc.main(["sbom", "--installed", "--deps",
                         str(self.root / "dependencies.lock")]), 0)
        self.assertEqual(json.loads(out.getvalue())["bomFormat"], "CycloneDX")
        self.assertIn("not installed", err.getvalue())

    def test_installed_versions_real_dpkg(self):
        import shutil
        from tools.supply_chain import installed_versions
        if shutil.which("dpkg-query") is None:
            self.skipTest("dpkg-query unavailable")
        result = installed_versions(["python3"])
        self.assertIsInstance(result, dict)  # may be empty on odd hosts

    def test_sbom_installed_uses_dpkg_versions(self):
        import io
        import json
        from contextlib import redirect_stderr, redirect_stdout
        from unittest import mock
        import tools.supply_chain as sc
        out_path = self.root / "sbom.json"
        with mock.patch.object(sc, "installed_versions",
                               return_value={"git": "2.39.2"}), \
                redirect_stderr(io.StringIO()), \
                redirect_stdout(io.StringIO()):
            self.assertEqual(
                sc.main(["sbom", "--installed", "--deps",
                         str(self.root / "dependencies.lock"),
                         "--output", str(out_path)]), 0)
        payload = json.loads(out_path.read_text(encoding="utf-8"))
        self.assertEqual(payload["components"][0]["version"], "2.39.2")
        self.assertIn("purl", payload["components"][0])


if __name__ == "__main__":
    unittest.main()
