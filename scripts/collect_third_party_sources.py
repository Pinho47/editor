# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Collect matching MSYS2 and Qt sources and notices for the GPL distribution.

Reads package archives without extracting executable content or running recipes.
Requires zstd.exe to read the existing MSYS2 binary package cache.
"""
from __future__ import annotations
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import os
import re
import shutil
from pathlib import Path
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parent.parent


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def download(item, directory):
    target = directory / item["filename"]
    if target.exists():
        if item.get("expected_sha256") and sha256(target) != item["expected_sha256"]:
            raise RuntimeError(f"Upstream checksum mismatch: {item['filename']}")
        return {**item, "sha256": sha256(target), "bytes": target.stat().st_size}
    temporary = target.with_suffix(target.suffix + ".download")
    request = urllib.request.Request(item["url"], headers={"User-Agent": "Editor-source-audit/0.1"})
    with urllib.request.urlopen(request, timeout=60) as response, temporary.open("wb") as output:
        total = 0
        while chunk := response.read(1024 * 1024):
            output.write(chunk)
            total += len(chunk)
        expected = response.headers.get("Content-Length")
        if expected is not None and total != int(expected):
            raise RuntimeError(f"Incomplete source download: {item['filename']}")
    temporary.replace(target)
    if item.get("expected_sha256") and sha256(target) != item["expected_sha256"]:
        raise RuntimeError(f"Upstream checksum mismatch: {item['filename']}")
    return {**item, "sha256": sha256(target), "bytes": target.stat().st_size}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=Path(os.environ["EDITOR_SOURCE_CACHE"]) if os.environ.get("EDITOR_SOURCE_CACHE") else None,
                        help="Pasta com pacotes *.pkg.tar.zst do MSYS2 (ou EDITOR_SOURCE_CACHE)")
    parser.add_argument("--zstd", type=Path, default=Path(os.environ.get("EDITOR_ZSTD") or shutil.which("zstd") or "zstd"),
                        help="Executavel zstd (padrao: o do PATH ou EDITOR_ZSTD)")
    parser.add_argument("--extra-cache", type=Path, action="append", default=[])
    args = parser.parse_args()
    if args.cache is None and not args.extra_cache:
        parser.error("informe --cache ou --extra-cache (ou defina EDITOR_SOURCE_CACHE)")
    manifest = json.loads((ROOT / "dist/package-manifest.json").read_text())
    required = {name: value for name, value in manifest["resolved_dependencies"].items()
                if not name.startswith(("qt6", "msvcp", "vcruntime", "concrt"))
                and name not in ("d3dcompiler_47.dll", "opengl32sw.dll")}
    owners = {}
    packages = {}
    cache_warnings = []
    notices_root = ROOT / "packaging/licenses/msys2"
    binary_archives = sorted(args.cache.glob("*.pkg.tar.zst")) if args.cache else []
    for extra in args.extra_cache:
        binary_archives.extend(sorted(extra.glob("*.pkg.tar.zst")))
    for binary_package in binary_archives:
        process = subprocess.Popen([str(args.zstd), "-dc", str(binary_package)],
                                   stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        info = {}
        matching = []
        notices = []
        archive_error = None
        try:
            with tarfile.open(fileobj=process.stdout, mode="r|") as archive:
                for member in archive:
                    if not member.isfile():
                        continue
                    if member.name == ".PKGINFO":
                        for line in archive.extractfile(member).read().decode("utf-8").splitlines():
                            if " = " in line:
                                key, value = line.split(" = ", 1)
                                info.setdefault(key, []).append(value)
                    name = Path(member.name).name.lower()
                    if "/bin/" in member.name and name in required:
                        actual = hashlib.sha256(archive.extractfile(member).read()).hexdigest()
                        if actual == required[name]["sha256"]:
                            matching.append(name)
                    if "/share/licenses/" in member.name and member.size < 2 * 1024 * 1024:
                        notices.append((Path(member.name).name, archive.extractfile(member).read()))
        except (tarfile.TarError, OSError) as error:
            archive_error = str(error)
        finally:
            process.stdout.read()
            process.stdout.close()
            process.wait()
        if process.returncode or archive_error:
            cache_warnings.append({"file": binary_package.name, "error": archive_error or f"zstd exit {process.returncode}"})
            print(f"Skipped unreadable cache archive: {binary_package.name}", flush=True)
            continue
        if not matching:
            continue
        name = info["pkgname"][0]
        version = info["pkgver"][0]
        base = info["pkgbase"][0]
        if not all(re.fullmatch(r"[A-Za-z0-9_.+:\-]+", value) for value in (name, version, base)):
            raise RuntimeError("Unsafe package metadata identifier")
        filename = f"{base}-{version.split(':')[-1]}.src.tar.zst"
        packages[name] = {"package": name, "version": version,
                          "license": info.get("license", []), "upstream": info.get("url", []),
                          "filename": filename,
                          "url": "https://repo.msys2.org/mingw/sources/" + filename,
                          "binary_archive_sha256": sha256(binary_package)}
        for dll in matching:
            owners[dll] = name
        directory = notices_root / name
        if notices:
            directory.mkdir(parents=True, exist_ok=True)
            for index, (notice_name, content) in enumerate(notices):
                (directory / f"{index:02d}-{notice_name}").write_bytes(content)
        print(f"Matched {name}: {len(matching)} DLLs", flush=True)
    unresolved = sorted(set(required) - set(owners))
    if unresolved:
        raise RuntimeError(f"No exact binary-package owner for: {unresolved}")
    downloads = list(packages.values())
    for module in ("qtbase", "qtdeclarative", "qtimageformats", "qtshadertools", "qtsvg"):
        filename = f"{module}-everywhere-src-6.8.3.tar.xz"
        url = "https://download.qt.io/archive/qt/6.8/6.8.3/submodules/" + filename
        checksum = urllib.request.urlopen(url + ".sha256", timeout=30).read().decode("ascii").split()[0]
        downloads.append({"package": module, "version": "6.8.3", "filename": filename,
                          "url": url, "expected_sha256": checksum,
                          "upstream_sha256_verified": True})
    destination = ROOT / "dist/third-party-sources"
    destination.mkdir(parents=True, exist_ok=True)
    results = []
    errors = []
    with ThreadPoolExecutor(max_workers=4) as pool:
        futures = {pool.submit(download, item, destination): item for item in downloads}
        for future in as_completed(futures):
            item = futures[future]
            try:
                result = future.result()
                results.append(result)
                print(f"Source {result['filename']}: {result['bytes']} bytes", flush=True)
            except Exception as error:
                errors.append({"filename": item["filename"], "error": str(error)})
                print(f"FAILED {item['filename']}: {error}", flush=True)
    inventory = {"application_license": "GPL-3.0-or-later", "binary_dll_owners": owners,
                 "binary_dll_sha256": {name: required[name]["sha256"] for name in owners},
                 "sources": sorted(results, key=lambda item: item["filename"]), "errors": errors,
                 "cache_warnings": cache_warnings,
                 "collection_complete": not errors and len(results) == len(downloads),
                 "note": "Matched MSYS2 DLL hashes to binary packages. Source packages include upstream sources and build recipes. Qt official 6.8.3 module archives accompany Qt SBOMs. Microsoft runtimes are system-library redistributables; their sources are not included."}
    (ROOT / "packaging/third-party-inventory.json").write_text(json.dumps(inventory, indent=2), encoding="utf-8")
    (destination / "SOURCE-INVENTORY.json").write_text(json.dumps(inventory, indent=2), encoding="utf-8")
    if errors:
        raise RuntimeError("Some corresponding source downloads failed; see inventory")
    print(f"Collected {len(results)} source archives for {len(owners)} matched DLLs and Qt", flush=True)


if __name__ == "__main__":
    main()
