# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Generate/verify signed updater metadata using the same libsodium API as the client.

The private key is read only from EDITOR_UPDATE_SIGNING_KEY (base64, 64 bytes).
Never writes or prints the private key. Use --generate-key outside a repository.
"""
from __future__ import annotations
import argparse
import base64
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re


class Sodium:
    def __init__(self, library: Path):
        self.api = ctypes.CDLL(str(library.resolve()))
        self.api.sodium_init.restype = ctypes.c_int
        if self.api.sodium_init() < 0:
            raise RuntimeError("libsodium initialization failed")
        self.api.crypto_sign_detached.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulonglong), ctypes.c_void_p, ctypes.c_ulonglong, ctypes.c_void_p]
        self.api.crypto_sign_detached.restype = ctypes.c_int
        self.api.crypto_sign_verify_detached.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ulonglong, ctypes.c_void_p]
        self.api.crypto_sign_verify_detached.restype = ctypes.c_int
        self.api.crypto_sign_keypair.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
        self.api.crypto_sign_keypair.restype = ctypes.c_int

    def verify(self, body: bytes, signature: bytes, public_key: bytes) -> bool:
        return len(signature) == 64 and len(public_key) == 32 and self.api.crypto_sign_verify_detached(signature, body, len(body), public_key) == 0

    def sign(self, body: bytes, secret: bytes) -> bytes:
        if len(secret) != 64:
            raise ValueError("Expected a 64-byte Ed25519 secret key")
        signature = ctypes.create_string_buffer(64)
        length = ctypes.c_ulonglong()
        if self.api.crypto_sign_detached(signature, ctypes.byref(length), body, len(body), secret) != 0 or length.value != 64:
            raise RuntimeError("Signing failed")
        return signature.raw


def digest(path: Path) -> str:
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def manifest(installer: Path, version: str, minimum_windows_build: int) -> bytes:
    if not re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", version):
        raise ValueError("Stable major.minor.patch version required")
    if installer.name != f"Editor-{version}-x64-setup.exe" or not 1 <= installer.stat().st_size <= 2**31:
        raise ValueError("Unexpected installer name or size")
    if not isinstance(minimum_windows_build, int) or not 10240 <= minimum_windows_build <= 2**31 - 1:
        raise ValueError("Invalid minimum Windows build")
    return json.dumps({"schema": 1, "version": version, "tag": f"v{version}", "platform": "windows-x64",
        "fileName": installer.name, "size": installer.stat().st_size, "sha256": digest(installer),
        "minimumWindowsBuild": minimum_windows_build}, sort_keys=True, separators=(",", ":")).encode("utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sodium", type=Path, required=True)
    parser.add_argument("--installer", type=Path)
    parser.add_argument("--version")
    parser.add_argument("--public-key")
    parser.add_argument("--minimum-windows-build", type=int, default=17763)
    parser.add_argument("--generate-key", type=Path, help="New private-key file outside the repository")
    args = parser.parse_args()
    sodium = Sodium(args.sodium)
    if args.generate_key:
        target = args.generate_key.resolve()
        repository = Path(__file__).resolve().parent.parent
        if target.is_relative_to(repository):
            parser.error("Private keys must be stored outside the repository")
        pk, sk = ctypes.create_string_buffer(32), ctypes.create_string_buffer(64)
        if sodium.api.crypto_sign_keypair(pk, sk) != 0:
            raise RuntimeError("Key generation failed")
        descriptor = os.open(target, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
        with os.fdopen(descriptor, "wb") as file:
            file.write(base64.b64encode(sk.raw))
        print("Public key:", base64.b64encode(pk.raw).decode("ascii"))
        print("Private key saved outside repository. Restrict its Windows ACL and store an offline backup.")
        return 0
    if not args.installer or not args.version or not args.public_key:
        parser.error("--installer, --version and --public-key are required for signing")
    public = base64.b64decode(args.public_key, validate=True)
    secret = base64.b64decode(os.environ.get("EDITOR_UPDATE_SIGNING_KEY", ""), validate=True)
    body = manifest(args.installer, args.version, args.minimum_windows_build)
    signature = sodium.sign(body, secret)
    if not sodium.verify(body, signature, public):
        raise RuntimeError("Signing key does not match configured public key")
    (args.installer.parent / "update-manifest.json").write_bytes(body)
    (args.installer.parent / "update-manifest.sig").write_bytes(signature)
    print("Manifest signed and verified:", args.version)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
