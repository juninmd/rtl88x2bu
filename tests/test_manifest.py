import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools.manifest import (generate_manifest, parse_dkms_conf,
                            parse_manifest, sha256_file, verify_manifest)


class ManifestTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "src").mkdir()
        (self.root / "src" / "a.c").write_text("int a;\n")
        (self.root / "README.md").write_text("hi\n")

    def tearDown(self):
        self.tmp.cleanup()

    def test_round_trip_verifies(self):
        errors = verify_manifest(self.root, generate_manifest(self.root))
        self.assertEqual(errors, [])

    def test_empty_tree_generates_empty_manifest(self):
        empty = Path(self.tmp.name) / "empty"
        empty.mkdir()
        self.assertEqual(generate_manifest(empty), "")

    def test_tampered_file_detected(self):
        manifest = generate_manifest(self.root)
        (self.root / "src" / "a.c").write_text("evil\n")
        errors = verify_manifest(self.root, manifest)
        self.assertTrue(any("mismatch" in e for e in errors), errors)

    def test_missing_file_detected(self):
        manifest = generate_manifest(self.root)
        (self.root / "README.md").unlink()
        errors = verify_manifest(self.root, manifest)
        self.assertTrue(any("missing" in e for e in errors), errors)

    def test_unlisted_added_file_detected(self):
        manifest = generate_manifest(self.root)
        (self.root / "src" / "evil.c").write_text("x\n")
        errors = verify_manifest(self.root, manifest)
        self.assertTrue(any("unlisted" in e for e in errors), errors)

    def test_generated_artifacts_and_caches_excluded(self):
        (self.root / "x.ko").write_bytes(b"\x00")
        (self.root / "__pycache__").mkdir()
        (self.root / "__pycache__" / "y.pyc").write_bytes(b"\x00")
        errors = verify_manifest(self.root, generate_manifest(self.root))
        self.assertEqual(errors, [])

    def test_traversal_and_absolute_entries_rejected(self):
        digest = "a" * 64
        for bad in (f"{digest}  ../escape.txt", f"{digest}  /etc/passwd",
                    f"{digest}  ./src/a.c", f"{digest}  x.ko",
                    f"{digest}  sub\\win.txt"):
            _, errors = parse_manifest(bad + "\n")
            self.assertTrue(errors, bad)

    def test_malformed_and_duplicate_entries_rejected(self):
        digest = "b" * 64
        _, errors = parse_manifest("not-a-hash  src/a.c\n")
        self.assertTrue(errors)
        _, errors = parse_manifest(
            f"{digest}  src/a.c\n{digest}  src/a.c\n")
        self.assertTrue(any("duplicate" in e for e in errors), errors)
        _, errors = parse_manifest("abc123  src/a.c\n")
        self.assertTrue(errors)  # short hash

    def test_sha256_file_known_vector(self):
        target = self.root / "vec.bin"
        target.write_bytes(b"abc")
        self.assertEqual(
            sha256_file(target),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")

    def test_unicode_filename_round_trip(self):
        (self.root / "caf\u00e9.txt").write_text("ok\n")
        errors = verify_manifest(self.root, generate_manifest(self.root))
        self.assertEqual(errors, [])

    def test_symlink_escaping_root_detected(self):
        outside = Path(self.tmp.name + "-outside.txt")
        outside.write_text("outside\n")
        link = self.root / "link.txt"
        try:
            link.symlink_to(outside)
        except OSError as exc:  # pragma: no cover - platform without links
            self.skipTest(str(exc))
        digest = sha256_file(outside)
        errors = verify_manifest(self.root, f"{digest}  link.txt\n")
        self.assertTrue(any("escapes" in e for e in errors), errors)
        outside.unlink()

    def test_parse_dkms_conf(self):
        parsed = parse_dkms_conf(
            'PACKAGE_NAME="rtl88x2bu"\nPACKAGE_VERSION="5.6.1"\n')
        self.assertEqual(parsed["PACKAGE_NAME"], "rtl88x2bu")
        self.assertEqual(parsed["PACKAGE_VERSION"], "5.6.1")


class CliTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "a.txt").write_text("data\n")

    def tearDown(self):
        self.tmp.cleanup()

    def test_generate_and_verify_via_main(self):
        from contextlib import redirect_stderr, redirect_stdout
        from tools.manifest import main
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(main(["generate", str(self.root)]), 0)
        self.assertIn("a.txt", out.getvalue())
        (self.root / "SHA256SUMS").write_text(out.getvalue())
        with redirect_stdout(io.StringIO()):
            self.assertEqual(main(["verify", str(self.root)]), 0)
        (self.root / "a.txt").write_text("tampered\n")
        with redirect_stderr(io.StringIO()):
            self.assertEqual(main(["verify", str(self.root)]), 1)

    def test_main_usage_and_missing_manifest(self):
        from contextlib import redirect_stderr
        from tools.manifest import main
        with redirect_stderr(io.StringIO()):
            self.assertEqual(main([]), 2)
            self.assertEqual(main(["frob", str(self.root)]), 2)
            self.assertEqual(main(["verify", str(self.root)]), 2)


if __name__ == "__main__":
    unittest.main()
