# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Package a clean CI build for a reviewed GitHub Release; never publishes it.

Requires explicit clean-Windows acceptance and corresponding sources. Local
candidate packaging remains available separately in package_windows.py.
"""
from __future__ import annotations
import argparse
import base64
import ctypes
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import zipfile
from update_manifest import Sodium, manifest, digest

ROOT = Path(__file__).resolve().parent.parent


def run(*args, **kwargs):
    return subprocess.run(*args, check=True, **kwargs)


def validate_acceptance(settings: dict, version: str, root: Path) -> None:
    acceptance = (root / settings.get("acceptanceReport", "")).resolve()
    if not acceptance.is_relative_to(root.resolve()) or not settings.get("cleanWindowsValidated") or not acceptance.is_file():
        raise RuntimeError("Clean-Windows acceptance report required before preparing a public release")
    report = json.loads(acceptance.read_text())
    if report.get("version") != version or not all(report.get(field) is True for field in
        ("install", "update", "projectsPreserved", "cancelSave", "exportProtection", "multipleInstances")):
        raise RuntimeError("Incomplete/version-mismatched clean-Windows acceptance")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/CI")
    parser.add_argument("--iscc", type=Path, required=True)
    parser.add_argument("--candidate", action="store_true", help="Local signed candidate for Windows acceptance; never used by the release workflow")
    args = parser.parse_args()
    settings = json.loads((ROOT / "packaging/release-settings.json").read_text())
    version = re.search(r"project\(VideoEditor VERSION ([0-9.]+)", (ROOT / "CMakeLists.txt").read_text()).group(1)
    if os.environ.get("GITHUB_REF_NAME") != f"v{version}" or settings["repository"] != os.environ.get("GITHUB_REPOSITORY"):
        raise RuntimeError("Tag/version/official repository mismatch")
    public = base64.b64decode(settings["publicKey"], validate=True)
    if len(public) != 32:
        raise RuntimeError("Invalid public key")
    if not args.candidate:
        validate_acceptance(settings, version, ROOT)
    from package_windows import imports, clean_environment
    build = args.build_dir.resolve()
    cache = {}
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        if "=" in line and ":" in line.split("=", 1)[0] and not line.startswith(("//", "#")):
            key, value = line.split("=", 1)
            cache[key.split(":", 1)[0]] = value
    if cache.get("EDITOR_ENABLE_UPDATES") != "ON" or cache.get("CMAKE_PROJECT_NAME") != "VideoEditor" or Path(cache.get("CMAKE_HOME_DIRECTORY", "")).resolve() != ROOT.resolve():
        raise RuntimeError("Use a clean release build with the updater enabled")
    commit = run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    tag_commit = run(["git", "rev-parse", f"refs/tags/v{version}^{{commit}}"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    dirty = run(["git", "status", "--porcelain", "--untracked-files=no"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    if dirty or commit != tag_commit or commit != os.environ.get("GITHUB_SHA"):
        raise RuntimeError("Build a clean checkout of the exact version tag")
    binary = build / "bin/Release"
    if not binary.is_dir():
        binary = build / "bin"
    run([str(binary / "editor-update-helper.exe"), "--self-test"], cwd=binary)
    run([str(binary / "editor.exe"), "--update-self-test"], cwd=binary)
    output = ROOT / ("dist/update-candidate" if args.candidate else "dist/release")
    stage = ROOT / "build/release-stage"
    for path in (output, stage):
        if not path.resolve().is_relative_to(ROOT.resolve()) or path.is_symlink():
            raise RuntimeError("Unsafe staging path")
        if path.exists():
            if any(item.is_symlink() for item in path.rglob("*")):
                raise RuntimeError("Link in staging tree")
            shutil.rmtree(path)
        path.mkdir(parents=True)
    for name in ("editor.exe", "editor-update-helper.exe", "libsodium.dll"):
        shutil.copy2(binary / name, stage / name)
    dependency = ROOT / "build/dependencies"
    qt = dependency / "Qt/6.8.3/msvc2022_64"
    runtime = dependency / "installed/x64-windows"
    run([str(qt / "bin/windeployqt.exe"), "--release", "--qmldir", str(ROOT / "ui/qml"),
        "--no-translations", "--no-opengl-sw", str(stage / "editor.exe")])
    system = Path(os.environ["SystemRoot"]) / "System32"
    runtime_sources = [binary, runtime / "bin", qt / "bin"]
    queue = list(stage.rglob("*.dll")) + list(stage.glob("*.exe"))
    seen = set()
    while queue:
        file = queue.pop()
        if file in seen:
            continue
        seen.add(file)
        for name in imports(file):
            if (stage / name).exists() or (file.parent / name).exists() or name.startswith(("api-ms-", "ext-ms-")):
                continue
            origin = next((directory / name for directory in runtime_sources if (directory / name).is_file()), None)
            if origin is None:
                if (system / name).is_file() and not name.startswith(("msvcp", "vcruntime", "concrt", "vcomp")):
                    continue
                raise RuntimeError(f"Missing runtime dependency: {name}")
            target = stage / name
            shutil.copy2(origin, target)
            queue.append(target)
    (stage / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=.\nQmlImports=qml\n")
    codecs = list(stage.glob("avcodec*.dll"))
    if len(codecs) != 1:
        raise RuntimeError("Expected one FFmpeg codec runtime")
    with os.add_dll_directory(str(stage)):
        codec = ctypes.CDLL(str(codecs[0]))
        codec.avcodec_configuration.restype = ctypes.c_char_p
        codec.avcodec_license.restype = ctypes.c_char_p
        configuration = codec.avcodec_configuration().decode("utf-8")
        license_text = codec.avcodec_license().decode("utf-8")
    if "--enable-nonfree" in configuration or "nonfree" in license_text.lower():
        raise RuntimeError("Non-redistributable FFmpeg build rejected")
    (output / "ffmpeg-build.json").write_text(json.dumps({"configuration": configuration, "license": license_text}, indent=2))
    shutil.copy2(ROOT / "LICENSE", stage / "LICENSE")
    shutil.copy2(ROOT / "NOTICE", stage / "NOTICE")
    shutil.copy2(ROOT / "ui/qml/fonts/OFL.txt", stage / "Inter-OFL.txt")
    notices = stage / "licenses"
    for copyright_file in (runtime / "share").rglob("copyright"):
        target = notices / copyright_file.relative_to(runtime / "share")
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(copyright_file, target)
    shutil.copytree(ROOT / "packaging/licenses", notices / "project-license-texts")
    shutil.copytree(qt / "sbom", notices / "qt-sbom")
    source_archive = output / f"Editor-{version}-source.zip"
    run(["git", "archive", "--format=zip", f"--output={source_archive}", "HEAD"], cwd=ROOT)
    shutil.copy2(source_archive, stage / source_archive.name)
    label = "CANDIDATO LOCAL — avaliação pendente" if args.candidate else "release pública"
    (stage / "DISTRIBUTION-STATUS.txt").write_text(f"EDITOR — {label} GPL-3.0-or-later\nFontes correspondentes e receitas acompanham este pacote.\n", encoding="utf-8-sig")
    qt_source = dependency / "qt-everywhere-src-6.8.3.tar.xz"
    if not qt_source.is_file():
        raise RuntimeError("Download corresponding Qt sources before packaging")
    shutil.copy2(qt_source, output / qt_source.name)
    registry = dependency / "vcpkg"
    source_count = 0
    for source in sorted((registry / "buildtrees").glob("*/src")):
        port = source.parent.name
        target = output / f"dependency-{port}-sources.zip"
        with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for folder, prefix in ((source, "src"), (registry / "ports" / port, "recipe")):
                for file in folder.rglob("*"):
                    if file.is_file() and not file.is_symlink() and ".git" not in file.parts:
                        archive.write(file, f"{prefix}/{file.relative_to(folder).as_posix()}")
        source_count += 1
    if not source_count or not any(output.glob("dependency-ffmpeg-sources.zip")) or not any(output.glob("dependency-libsodium-sources.zip")):
        raise RuntimeError("Corresponding dependency sources missing")
    shutil.copy2(ROOT / "vcpkg.json", output / "dependency-lock.json")
    smoke = run([str(stage / "editor.exe"), "--smoke"], cwd=stage, env=clean_environment(stage), capture_output=True, timeout=30)
    transcript = smoke.stdout + smoke.stderr
    (output / "smoke.log").write_bytes(transcript)
    if b"QML carregado com sucesso" not in transcript or any(token in transcript for token in (b"ReferenceError", b"TypeError", b"failed to load")):
        raise RuntimeError("Packaged QML smoke failed")
    run([str(stage / "editor-update-helper.exe"), "--self-test"], cwd=stage, env=clean_environment(stage))
    run([str(stage / "editor.exe"), "--update-self-test"], cwd=stage, env=clean_environment(stage))
    run([str(args.iscc), f"/DStageDir={stage}", f"/DAppVersion={version}", f"/O{output}", str(ROOT / "packaging/editor.iss")])
    old_name = output / f"Editor-{version}-x64-local-setup.exe"
    installer = output / f"Editor-{version}-x64-setup.exe"
    old_name.rename(installer)
    body = manifest(installer, version, settings["minimumWindowsBuild"])
    sodium = Sodium(binary / "libsodium.dll")
    secret = base64.b64decode(os.environ.get("EDITOR_UPDATE_SIGNING_KEY", ""), validate=True)
    signature = sodium.sign(body, secret)
    if not sodium.verify(body, signature, public):
        raise RuntimeError("Signing key mismatch")
    (output / "update-manifest.json").write_bytes(body)
    (output / "update-manifest.sig").write_bytes(signature)
    checksums = {file.name: digest(file) for file in sorted(output.iterdir()) if file.is_file()}
    if any(file.stat().st_size >= 2**31 for file in output.iterdir()):
        raise RuntimeError("Asset exceeds GitHub's 2 GiB limit; split source archives before release")
    (output / "SHA256SUMS.txt").write_text("".join(f"{hash_value}  {name}\n" for name, hash_value in checksums.items()), encoding="ascii")
    (output / "release-build.json").write_text(json.dumps({"version": version, "commit": os.environ["GITHUB_SHA"],
        "repository": settings["repository"], "releaseReady": not args.candidate, "files": checksums}, indent=2))
    print("Reviewed release artifacts prepared:", output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
