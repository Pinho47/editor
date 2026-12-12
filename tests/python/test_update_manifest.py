# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import ctypes
import hashlib
import importlib.util
import json
import os
import sys
import subprocess
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
spec = importlib.util.spec_from_file_location("update_manifest", ROOT / "scripts/update_manifest.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
package_spec = importlib.util.spec_from_file_location("package_release", ROOT / "scripts/package_release.py")
package = importlib.util.module_from_spec(package_spec)
package_spec.loader.exec_module(package)


class ManifestTests(unittest.TestCase):
    def test_public_release_requires_versioned_acceptance(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            settings = {"acceptanceReport": "acceptance.json", "cleanWindowsValidated": False}
            with self.assertRaises(RuntimeError):
                package.validate_acceptance(settings, "1.2.3", root)
            report = {"version": "1.2.3", **{field: True for field in
                ("install", "update", "projectsPreserved", "cancelSave", "exportProtection", "multipleInstances")}}
            (root / "acceptance.json").write_text(json.dumps(report))
            settings["cleanWindowsValidated"] = True
            package.validate_acceptance(settings, "1.2.3", root)
            with self.assertRaises(RuntimeError):
                package.validate_acceptance(settings, "1.2.4", root)
    def test_metadata_binds_exact_installer(self):
        with tempfile.TemporaryDirectory() as directory:
            installer = Path(directory) / "Editor-1.2.3-x64-setup.exe"
            installer.write_bytes(b"fixture")
            body = module.manifest(installer, "1.2.3", 17763)
            metadata = json.loads(body)
            self.assertEqual(metadata["sha256"], hashlib.sha256(b"fixture").hexdigest())
            self.assertEqual(metadata["size"], 7)
            self.assertEqual(metadata["tag"], "v1.2.3")
            self.assertEqual(body, module.manifest(installer, "1.2.3", 17763))

    def test_unstable_or_mismatched_versions_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            installer = Path(directory) / "Editor-1.2.3-x64-setup.exe"
            installer.write_bytes(b"fixture")
            for version in ("v1.2.3", "1.2", "1.2.3-beta", "01.2.3", "2.0.0", "../bad"):
                with self.assertRaises(ValueError):
                    module.manifest(installer, version, 17763)

    def test_empty_payload_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            installer = Path(directory) / "Editor-1.2.3-x64-setup.exe"
            installer.write_bytes(b"")
            with self.assertRaises(ValueError):
                module.manifest(installer, "1.2.3", 17763)
            installer.write_bytes(b"fixture")
            for minimum in (10239, 17763.5, 2**31):
                with self.assertRaises(ValueError):
                    module.manifest(installer, "1.2.3", minimum)

    @unittest.skipUnless(os.environ.get("EDITOR_TEST_SODIUM_DLL"), "Set EDITOR_TEST_SODIUM_DLL to exercise real signing")
    def test_real_signature_roundtrip_and_tampering(self):
        sodium = module.Sodium(Path(os.environ["EDITOR_TEST_SODIUM_DLL"]))
        public, secret = ctypes.create_string_buffer(32), ctypes.create_string_buffer(64)
        self.assertEqual(sodium.api.crypto_sign_keypair(public, secret), 0)
        body = b'{"version":"1.2.3"}'
        signature = sodium.sign(body, secret.raw)
        self.assertTrue(sodium.verify(body, signature, public.raw))
        self.assertFalse(sodium.verify(body + b" ", signature, public.raw))
        self.assertFalse(sodium.verify(body, signature, b"x" * 32))
        self.assertFalse(sodium.verify(body, signature[:-1], public.raw))

    @unittest.skipUnless(os.environ.get("EDITOR_TEST_SODIUM_DLL"), "Set EDITOR_TEST_SODIUM_DLL for signing CLI")
    def test_signing_cli_never_publishes_private_key(self):
        sodium_path = Path(os.environ["EDITOR_TEST_SODIUM_DLL"])
        sodium = module.Sodium(sodium_path)
        public, secret = ctypes.create_string_buffer(32), ctypes.create_string_buffer(64)
        self.assertEqual(sodium.api.crypto_sign_keypair(public, secret), 0)
        encoded_secret = base64.b64encode(secret.raw).decode("ascii")
        environment = dict(os.environ, EDITOR_UPDATE_SIGNING_KEY=encoded_secret)
        with tempfile.TemporaryDirectory() as directory:
            installer = Path(directory) / "Editor-1.2.3-x64-setup.exe"
            installer.write_bytes(b"signed installer fixture")
            process = subprocess.run([sys.executable, str(ROOT / "scripts/update_manifest.py"),
                "--sodium", str(sodium_path), "--installer", str(installer), "--version", "1.2.3",
                "--public-key", base64.b64encode(public.raw).decode("ascii")],
                env=environment, capture_output=True, text=True)
            self.assertEqual(process.returncode, 0, process.stderr)
            body = (installer.parent / "update-manifest.json").read_bytes()
            signature = (installer.parent / "update-manifest.sig").read_bytes()
            self.assertTrue(sodium.verify(body, signature, public.raw))
            self.assertNotIn(encoded_secret, process.stdout + process.stderr + body.decode())


if __name__ == "__main__":
    unittest.main()
