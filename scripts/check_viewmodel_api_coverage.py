#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check ProjectViewModel test references and direct QML method calls."""

from __future__ import annotations

import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "apps" / "editor" / "src" / "ProjectViewModel.h"
TEST_DIR = ROOT / "tests"
QML_DIR = ROOT / "ui" / "qml"


CPP_NON_CODE = re.compile(
    r'((?:u8|u|U|L)?R"([^ ()\\]{0,16})\(.*?\)\2"|'
    r'(?:u8|u|U|L)?"(?:\\.|[^"\\])*"|'
    r"'(?:\\.|[^'\\])*'|/\*.*?\*/|//[^\r\n]*)",
    re.DOTALL,
)

VIEWMODEL_DECLARATION = re.compile(
    r"\b(?:editor::app::)?ProjectViewModel\s*(?:[*&]\s*)?"
    r"(?P<name>[A-Za-z_]\w*)\b"
)


def strip_cpp_non_code(source: str) -> str:
    """Remove comments and literals so only executable source is scanned."""
    return CPP_NON_CODE.sub(" ", source)


def strip_qml_comments_and_strings(source: str) -> str:
    """Remove comments and strings so examples cannot count as QML calls."""
    token = re.compile(
        r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\''
        r'|/\*.*?\*/|//[^\r\n]*',
        re.DOTALL,
    )
    return token.sub("", source)


def main() -> int:
    header = HEADER.read_text(encoding="utf-8")
    declarations = re.findall(
        r"Q_INVOKABLE\s+(?:[\w:<>*&]+\s+)+(?P<name>[A-Za-z_]\w*)\s*\(",
        header,
        re.MULTILINE,
    )
    if not declarations:
        print(f"Nenhum Q_INVOKABLE encontrado em {HEADER}", file=sys.stderr)
        return 2

    test_sources = sorted(TEST_DIR.rglob("*.cpp"))
    cleaned_sources = {
        path: strip_cpp_non_code(path.read_text(encoding="utf-8"))
        for path in test_sources
    }
    referenced: dict[str, list[Path]] = {}
    missing: list[str] = []

    for name in declarations:
        matches = []
        matcher_template = r"\b{receiver}\s*(?:\.|->)\s*{method}\s*\("
        for path, source in cleaned_sources.items():
            receivers = {
                match.group("name")
                for match in VIEWMODEL_DECLARATION.finditer(source)
            }
            if any(
                re.search(
                    matcher_template.format(
                        receiver=re.escape(receiver),
                        method=re.escape(name),
                    ),
                    source,
                )
                for receiver in receivers
            ):
                matches.append(path)
        if matches:
            referenced[name] = matches
        else:
            missing.append(name)

    unique_names = sorted(set(declarations))
    print(f"Chamadas estáticas de Q_INVOKABLE em instâncias de ProjectViewModel: {len(referenced)}/{len(unique_names)} métodos referenciados em testes C++.")
    for name in unique_names:
        files = referenced.get(name, [])
        if files:
            labels = ", ".join(str(path.relative_to(ROOT)).replace("\\", "/") for path in files)
            print(f"  [OK] {name}: {labels}")
        else:
            print(f"  [FALTA] {name}")

    qml_sources = [
        strip_qml_comments_and_strings(path.read_text(encoding="utf-8"))
        for path in sorted(QML_DIR.rglob("*.qml"))
    ]
    qml_methods = sorted(set(re.findall(
        r"\bprojectVm\.([A-Za-z_]\w*)\s*\(", "\n".join(qml_sources)
    )))
    undeclared_qml_methods = [name for name in qml_methods if name not in unique_names]
    print(f"Chamadas diretas de projectVm no QML: {len(qml_methods)} métodos distintos.")
    if undeclared_qml_methods:
        print("  [FALTA] QML chama nomes não declarados como Q_INVOKABLE: "
              + ", ".join(undeclared_qml_methods))
    else:
        print("  [OK] Todas as chamadas diretas do QML correspondem a Q_INVOKABLE.")

    if missing or undeclared_qml_methods:
        if missing:
            print("Há Q_INVOKABLE sem referência em testes C++.", file=sys.stderr)
        if undeclared_qml_methods:
            print("Há chamadas QML sem declaração Q_INVOKABLE.", file=sys.stderr)
        return 1
    if not qml_sources:
        print(f"Nenhum arquivo QML encontrado em {QML_DIR}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
