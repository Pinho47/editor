# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Assemble the local open-source distribution with corresponding source archives."""
from pathlib import Path
import hashlib
import json
import zipfile

ROOT = Path(__file__).resolve().parent.parent
DIST = ROOT / "dist"


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    manifest = json.loads((DIST / "package-manifest.json").read_text())
    inventory_path = ROOT / "packaging/third-party-inventory.json"
    inventory = json.loads(inventory_path.read_text())
    if not inventory["collection_complete"] or inventory["errors"]:
        raise RuntimeError("Corresponding-source collection is incomplete")
    version = manifest["version"]
    installer = DIST / f"Editor-{version}-x64-local-setup.exe"
    source = DIST / f"Editor-{version}-source.zip"
    if manifest["application_source_sha256"] != sha256(source):
        raise RuntimeError("Application source archive does not match package manifest")
    validation_report = DIST / "validation-report.json"
    validation = None
    if validation_report.exists():
        validation = json.loads(validation_report.read_text(encoding="utf-8"))
        if validation.get("installer_sha256") != sha256(installer):
            raise RuntimeError("Validation report belongs to another installer")
    own_sources = set(manifest["files"])
    if any(name.startswith(("Test", "Preview")) and name.endswith(".exe") for name in own_sources):
        raise RuntimeError("Development executable in runtime package")
    target = DIST / f"Editor-{version}-open-source-candidate.zip"
    readme = (
        "EDITOR - DISTRIBUICAO OPEN SOURCE (GPLv3 OU POSTERIOR)\n"
        "Autor / Creditos: Pinho.\n\n"
        "Instale o arquivo Editor-" + version + "-x64-local-setup.exe.\n"
        "As fontes do Editor estao no ZIP -source.zip e tambem no aplicativo instalado.\n"
        "third-party-sources/ contem as fontes e receitas de build das dependencias.\n"
        "Mantenha este conjunto disponivel junto aos binarios ao redistribuir.\n\n"
        "Candidato local, sem assinatura digital. Instalacao, reinstalacao e\n"
        "desinstalacao foram exercitadas no Windows de desenvolvimento com\n"
        "ambiente restrito. Validacao em um Windows limpo continua pendente.\n"
        "A avaliacao auditiva humana tambem permanece pendente.\n"
        "README.md e docs/README.md reunem a documentacao atual.\n"
        "LICENSE e NOTICE trazem a licenca e o aviso de copyright.\n"
    )
    with zipfile.ZipFile(target, "w", zipfile.ZIP_STORED, allowZip64=True) as archive:
        for path in (installer, source, ROOT / "LICENSE", ROOT / "NOTICE", ROOT / "README.md"):
            archive.write(path, path.name)
        documentation = sorted(path for path in (ROOT / "docs").rglob("*") if path.is_file())
        for path in documentation:
            archive.write(path, path.relative_to(ROOT).as_posix())
        archive.writestr("LEIA-ME.txt", readme)
        if validation is not None:
            archive.write(validation_report, "validation-report.json")
        public_manifest = {"version": version, "application_license": manifest["application_license"],
                           "release_ready": manifest["release_ready"],
                           "installer_sha256": sha256(installer), "application_source_sha256": sha256(source),
                           "runtime_files": manifest["files"],
                           "documentation_files": {
                               path.relative_to(ROOT).as_posix(): sha256(path)
                               for path in [ROOT / "README.md", ROOT / "NOTICE", *documentation]
                           }}
        if validation is not None:
            public_manifest["validation_report_sha256"] = sha256(validation_report)
        archive.writestr("RELEASE-MANIFEST.json", json.dumps(public_manifest, indent=2))
        archive.write(inventory_path, "third-party-sources/SOURCE-INVENTORY.json")
        for item in inventory["sources"]:
            path = DIST / "third-party-sources" / item["filename"]
            if sha256(path) != item["sha256"]:
                raise RuntimeError(f"Corresponding-source checksum mismatch: {path.name}")
            archive.write(path, "third-party-sources/" + path.name)
    with zipfile.ZipFile(target) as archive:
        failure = archive.testzip()
        if failure:
            raise RuntimeError(f"Corrupt distribution member: {failure}")
    bundle_sha256 = sha256(target)
    (DIST / (target.name + ".sha256")).write_text(f"{bundle_sha256}  {target.name}\n", encoding="ascii")
    print(f"Open-source candidate: {target}\nBytes: {target.stat().st_size}\nSHA256: {bundle_sha256}")

    kit = DIST / f"Editor-{version}-windows-validation.zip"
    kit_sources = {
        "windows_acceptance.ps1": ROOT / "scripts/windows_acceptance.ps1",
        "LICENSE": ROOT / "LICENSE",
        "NOTICE": ROOT / "NOTICE",
    }
    kit_manifest = {
        "schema": 1,
        "version": version,
        "expected_installer_sha256": sha256(installer),
        "expected_complete_bundle_sha256": bundle_sha256,
        "files": {name: sha256(path) for name, path in kit_sources.items()},
        "independent_clean_windows_validation_completed": False,
    }
    acceptance_template = {
        "schema": 1,
        "version": version,
        "installer_sha256": sha256(installer),
        "result": "pending",
        "machine": {
            "windows_version": None,
            "gpu": None,
            "driver": None,
            "independent_clean_windows_confirmed_by_human": None,
        },
        "automated_report": None,
        "manual_checks": {
            "startup_and_layout": None,
            "import_playback_seek": None,
            "timeline_undo_redo": None,
            "save_reopen_cancel_discard": None,
            "text_effects_transitions": None,
            "resolution_fps_and_codecs": None,
            "bitrate_quality": None,
            "human_listening": None,
            "cancel_and_output_protection": None,
            "multiple_instances_and_projects_preserved": None,
        },
        "notes": [],
        "production_ready": False,
    }
    kit_readme = (
        f"KIT DE ACEITE WINDOWS DO EDITOR {version}\n\n"
        f"Extraia o pacote completo Editor-{version}-open-source-candidate.zip em uma pasta.\n"
        "Use este kit em outro Windows limpo para fechar a pendencia de distribuicao.\n"
        "Nao exige Python, Qt, FFmpeg CLI nem Visual Studio.\n\n"
        "Verificacao de integridade, sem instalar:\n"
        "powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\\windows_acceptance.ps1 -PackageDirectory C:\\QA\\Editor -Mode Integrity\n\n"
        "Instalacao, reinstalacao, smoke isolado e desinstalacao:\n"
        "powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\\windows_acceptance.ps1 -PackageDirectory C:\\QA\\Editor -Mode InstallCycle\n\n"
        "O ciclo recusa substituir uma instalacao existente. Os logs ficam em uma nova\n"
        "pasta Editor-Validation-* dentro de TEMP; o caminho aparece na conclusao.\n"
        "Siga as verificacoes listadas em acceptance-template.json e preencha-o\n"
        "somente com o que foi realmente verificado.\n"
        "O script nao aprova automaticamente Windows limpo, escuta ou producao.\n"
        "KIT-MANIFEST.json vincula este kit ao instalador e ao pacote completo atuais.\n"
    )
    with zipfile.ZipFile(kit, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, path in kit_sources.items():
            archive.write(path, name)
        archive.writestr("KIT-MANIFEST.json", json.dumps(kit_manifest, indent=2))
        archive.writestr("acceptance-template.json", json.dumps(acceptance_template, indent=2))
        archive.writestr("README.txt", kit_readme)
    with zipfile.ZipFile(kit) as archive:
        failure = archive.testzip()
        if failure:
            raise RuntimeError(f"Corrupt validation kit member: {failure}")
    (DIST / (kit.name + ".sha256")).write_text(f"{sha256(kit)}  {kit.name}\n", encoding="ascii")
    print(f"Validation kit: {kit}\nBytes: {kit.stat().st_size}\nSHA256: {sha256(kit)}")


if __name__ == "__main__":
    main()
