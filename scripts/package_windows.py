# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Build a self-contained, local evaluation installer; never publishes a release.

Requires Inno Setup 6 and requirements-packaging.txt. Dependency resolution uses
PE imports, including delay imports, rather than copying entire toolchains.
"""
from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

import pefile

ROOT = Path(__file__).resolve().parent.parent


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def imports(path: Path) -> list[str]:
    with pefile.PE(str(path), fast_load=True) as pe:
        if pe.FILE_HEADER.Machine != 0x8664:
            raise RuntimeError(f"Non-x64 binary in package: {path}")
        pe.parse_data_directories(directories=[1, 13])
        entries = list(getattr(pe, "DIRECTORY_ENTRY_IMPORT", []))
        entries += list(getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", []))
        return sorted({item.dll.decode("ascii").lower() for item in entries})


def env_path(name: str) -> Path | None:
    value = os.environ.get(name, "").strip()
    return Path(value) if value else None


def default_msvc_redist() -> Path | None:
    explicit = env_path("EDITOR_MSVC_REDIST")
    if explicit:
        return explicit
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
    if vswhere.is_file():
        found = subprocess.run([str(vswhere), "-latest", "-products", "*", "-requires",
                                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                               capture_output=True, text=True).stdout.strip()
        if found:
            return Path(found) / "VC/Redist/MSVC"
    return None


def clean_environment(stage: Path) -> dict[str, str]:
    env = os.environ.copy()
    for key in list(env):
        if key.upper().startswith(("QT_", "QML", "EDITOR_TEST_")):
            env.pop(key)
    system = Path(env.get("SystemRoot", r"C:\Windows"))
    env["PATH"] = os.pathsep.join(map(str, [stage, system / "System32", system]))
    return env


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/Release")
    parser.add_argument("--qt-dir", type=Path, default=env_path("EDITOR_QT_DIR"), help="Qt 6.8.3 msvc2022_64 (ou EDITOR_QT_DIR)")
    parser.add_argument("--ffmpeg-dir", type=Path, default=env_path("EDITOR_FFMPEG_DIR") or env_path("FFMPEG_ROOT"), help="FFmpeg (ou EDITOR_FFMPEG_DIR)")
    parser.add_argument("--runtime-dir", type=Path, default=env_path("EDITOR_RUNTIME_DIR"), help="DLLs adicionais opcionais (ou EDITOR_RUNTIME_DIR)")
    parser.add_argument("--verified-runtime-dir", type=Path, default=ROOT / "build/_audit/verified-runtime")
    parser.add_argument("--msvc-redist", type=Path, default=default_msvc_redist(), help="VC/Redist/MSVC (detectado via vswhere)")
    parser.add_argument("--iscc", type=Path, default=Path(os.environ["LOCALAPPDATA"]) / "Programs/Inno Setup 6/ISCC.exe")
    parser.add_argument("--candidate", action="store_true", help="Explicitly allow a local evaluation package pending clean-Windows validation")
    parser.add_argument("--stage-only", action="store_true", help="Resolve and verify runtime without compiling the installer")
    args = parser.parse_args()
    if args.qt_dir is None or args.ffmpeg_dir is None:
        parser.error("--qt-dir e --ffmpeg-dir sao obrigatorios (ou defina EDITOR_QT_DIR e EDITOR_FFMPEG_DIR)")
    if not args.candidate:
        parser.error("Distribution clearance is pending. Use --candidate only for local evaluation.")
    version = re.search(r"project\(VideoEditor VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text()).group(1)
    exe = args.build_dir.resolve() / "bin/editor.exe"
    if not exe.is_file() or (not args.stage_only and not args.iscc.is_file()):
        raise RuntimeError("Build editor.exe and install Inno Setup 6 before packaging")
    cache = args.build_dir / "CMakeCache.txt"
    updater = cache.is_file() and "EDITOR_ENABLE_UPDATES:BOOL=ON" in cache.read_text()
    updater_files = [exe.parent / "editor-update-helper.exe", exe.parent / "libsodium.dll"]
    if updater and not all(path.is_file() for path in updater_files):
        raise RuntimeError("Updater-enabled build is missing editor-update-helper.exe or libsodium.dll")
    for name in ("GPL-3.0.txt", "LGPL-3.0.txt", "LGPL-2.1.txt"):
        license_file = ROOT / "packaging/licenses" / name
        if not license_file.is_file() or license_file.stat().st_size < 1000:
            raise RuntimeError(f"Missing full license text: {name}")
    dist = ROOT / "dist"
    stage = dist / "staging/Editor"
    if stage.exists():
        if stage.is_symlink() or any(p.is_symlink() for p in stage.rglob("*")):
            raise RuntimeError("Refusing to replace a staging tree containing links")
        if not stage.resolve().is_relative_to(dist.resolve()):
            raise RuntimeError("Staging path escaped dist")
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    shutil.copy2(exe, stage / exe.name)
    if updater:
        for path in updater_files:
            shutil.copy2(path, stage / path.name)
    env = os.environ.copy()
    env["PATH"] = str(args.qt_dir / "bin") + os.pathsep + env.get("PATH", "")
    subprocess.run([str(args.qt_dir / "bin/windeployqt.exe"), "--release", "--qmldir", str(ROOT / "ui/qml"),
                    "--no-translations", "--no-compiler-runtime", "--no-opengl-sw", "--skip-plugin-types", "qmltooling,generic",
                    str(stage / "editor.exe")], env=env, check=True)
    sources = [args.qt_dir / "bin", args.ffmpeg_dir / "bin", args.verified_runtime_dir]
    if args.runtime_dir:
        sources.append(args.runtime_dir)
    if args.msvc_redist:
        sources += sorted(args.msvc_redist.glob("*/x64/Microsoft.VC*.CRT"), reverse=True)
    system = Path(os.environ["SystemRoot"]) / "System32"
    resolved: dict[str, dict] = {}
    system_imports: set[str] = set()
    queue = sorted(stage.rglob("*.dll")) + sorted(stage.glob("*.exe"))
    visited: set[Path] = set()
    while queue:
        binary = queue.pop(0)
        if binary in visited:
            continue
        visited.add(binary)
        for name in imports(binary):
            local = binary.parent / name
            target = stage / name
            if local.is_file():
                queue.append(local)
                continue
            if target.is_file():
                queue.append(target)
                continue
            source = next((directory / name for directory in sources if (directory / name).is_file()), None)
            if source is not None:
                shutil.copy2(source, target)
                resolved[name] = {"source": str(source), "sha256": digest(target)}
                queue.append(target)
            elif name.startswith(("api-ms-", "ext-ms-")) or (system / name).is_file():
                system_imports.add(name)
            else:
                raise RuntimeError(f"Unresolved dependency {name} imported by {binary}")
    dll_directories = [os.add_dll_directory(str(stage))]
    codec_libraries = list(stage.glob("avcodec-*.dll"))
    if len(codec_libraries) != 1:
        raise RuntimeError("Expected exactly one packaged avcodec library")
    avcodec = ctypes.CDLL(str(codec_libraries[0]))
    metadata = {}
    for key in ("configuration", "license"):
        function = getattr(avcodec, "avcodec_" + key)
        function.restype = ctypes.c_char_p
        metadata[key] = function().decode("utf-8")
    licenses = stage / "licenses"
    licenses.mkdir()
    inventory_path = ROOT / "packaging/third-party-inventory.json"
    if not args.stage_only:
        inventory = json.loads(inventory_path.read_text())
        if not inventory.get("collection_complete") or inventory.get("errors"):
            raise RuntimeError("Collect corresponding dependency sources before creating the installer")
        for name, dependency in resolved.items():
            if name.startswith(("qt6", "msvcp", "vcruntime", "concrt")) or name in ("d3dcompiler_47.dll", "opengl32sw.dll"):
                continue
            if inventory.get("binary_dll_sha256", {}).get(name) != dependency["sha256"]:
                raise RuntimeError(f"Dependency source provenance mismatch: {name}")
        shutil.copy2(inventory_path, licenses / "THIRD-PARTY-INVENTORY.json")
    shutil.copytree(ROOT / "packaging/licenses", licenses / "texts")
    shutil.copy2(ROOT / "ui/qml/fonts/OFL.txt", licenses / "Inter-OFL.txt")
    shutil.copytree(args.qt_dir / "sbom", licenses / "qt-sbom")
    if (args.ffmpeg_dir / "share/licenses").exists():
        shutil.copytree(args.ffmpeg_dir / "share/licenses", licenses / "msys2-available-notices")
    shutil.copy2(ROOT / "README.md", stage / "README.md")
    shutil.copytree(ROOT / "docs", stage / "docs")
    shutil.copy2(ROOT / "LICENSE", stage / "LICENSE")
    shutil.copy2(ROOT / "NOTICE", stage / "NOTICE")
    source_archive = dist / f"Editor-{version}-source.zip"
    source_files = [ROOT / name for name in ("CMakeLists.txt", "README.md", "LICENSE", "NOTICE", "vcpkg.json", "CONTRIBUTING.md", "SECURITY.md", ".gitignore")]
    for directory in ("apps", "src", "ui", "tests", "scripts", "packaging", "docs", ".github"):
        source_files.extend(path for path in (ROOT / directory).rglob("*")
                            if path.is_file() and "__pycache__" not in path.parts and path.suffix != ".pyc")
    source_manifest = {str(path.relative_to(ROOT)).replace("\\", "/"): digest(path) for path in sorted(source_files)}
    with zipfile.ZipFile(source_archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(source_files):
            archive.write(path, "Editor/" + str(path.relative_to(ROOT)).replace("\\", "/"))
        archive.writestr("Editor/SOURCE-MANIFEST.json", json.dumps(source_manifest, indent=2))
    (stage / "source").mkdir()
    shutil.copy2(source_archive, stage / "source" / source_archive.name)
    (dist / (source_archive.name + ".sha256")).write_text(f"{digest(source_archive)}  {source_archive.name}\n", encoding="ascii")
    status = (
        "EDITOR - DISTRIBUICAO OPEN SOURCE (GPLv3 OU POSTERIOR)\n"
        "Autor / Creditos: Pinho.\n\n"
        "Candidato local auditado para avaliacao e aceite em Windows limpo.\n"
        "FFmpeg atual: " + metadata["license"] + ".\n"
        "Editor: GPLv3 ou posterior. Licenca em LICENSE e copyright em NOTICE.\n"
        "Codigo-fonte do aplicativo em source/.\n"
        "Fontes das dependencias no conjunto open source que acompanha o instalador.\n"
        "Pendente para selo publico: aceite em Windows limpo e avaliacao auditiva humana.\n"
        "Sem assinatura Authenticode; integridade por SHA-256 e manifesto Ed25519 no atualizador.\n"
        "Documentacao: README.md, docs/README.md, docs/COMPILAR.md e docs/DISTRIBUICAO.md.\n"
    )
    (stage / "DISTRIBUTION-STATUS.txt").write_text(status, encoding="utf-8-sig")
    (stage / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=.\nQmlImports=qml\n", encoding="utf-8")
    smoke = subprocess.run([str(stage / "editor.exe"), "--smoke"], cwd=stage,
                           env=clean_environment(stage), capture_output=True, timeout=30)
    (dist / "package-smoke.log").write_bytes(smoke.stdout + smoke.stderr)
    if smoke.returncode:
        raise RuntimeError(f"Packaged smoke failed: {smoke.returncode}; see dist/package-smoke.log")
    output = (smoke.stdout + smoke.stderr).decode("utf-8", errors="replace")
    if "QML carregado com sucesso" not in output or any(marker in output for marker in ("ReferenceError", "TypeError", "failed to load")):
        raise RuntimeError("Packaged smoke did not load QML cleanly; see dist/package-smoke.log")
    manifest = {
        "version": version, "application_license": "GPL-3.0-or-later", "release_ready": False, "purpose": "local-evaluation",
        "application_source_sha256": digest(source_archive),
        "ffmpeg": metadata, "resolved_dependencies": resolved,
        "windows_imports": sorted(system_imports), "smoke_exit_code": smoke.returncode,
        "files": {str(p.relative_to(stage)): digest(p) for p in sorted(stage.rglob("*")) if p.is_file()},
    }
    (dist / "package-manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    if args.stage_only:
        print(f"Verified staging: {stage}")
        return 0
    subprocess.run([str(args.iscc), f"/DStageDir={stage}", f"/DAppVersion={version}",
                    f"/O{dist}", str(ROOT / "packaging/editor.iss")], check=True)
    installer = dist / f"Editor-{version}-x64-local-setup.exe"
    (dist / (installer.name + ".sha256")).write_text(f"{digest(installer)}  {installer.name}\n", encoding="ascii")
    print(f"Local installer: {installer}\nSHA256: {digest(installer)}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (RuntimeError, OSError, subprocess.SubprocessError) as error:
        print(f"Packaging failed: {error}", file=sys.stderr)
        raise SystemExit(1)
