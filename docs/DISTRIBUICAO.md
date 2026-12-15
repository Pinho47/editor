# Distribuição do Editor

O Editor para Windows x64 é distribuído como software livre sob licença
**GPLv3 ou posterior** (`LICENSE` e `NOTICE`), acompanhado do código-fonte do
aplicativo, das fontes correspondentes das dependências de terceiros, de avisos de licença
e de ferramentas de verificação de integridade.

## Release no GitHub

Cada versão é publicada em [Releases](https://github.com/Pinho47/editor/releases) com:

| Arquivo | Conteúdo |
| --- | --- |
| `Editor-<versão>-x64-setup.exe` | Instalador por usuário com aplicativo, runtime, documentação, licenças e fontes do Editor |
| `update-manifest.json` / `update-manifest.sig` | Manifesto do atualizador (versão, tamanho e SHA-256 do instalador) e sua assinatura Ed25519 |
| `Editor-<versão>-third-party-sources.zip` | Fontes correspondentes do FFmpeg e das bibliotecas distribuídas, com `SOURCE-INVENTORY.json` |

O código do Editor de cada versão fica na tag `v<versão>` deste repositório.

## Artefatos locais em `dist/`

| Artefato | Conteúdo |
| --- | --- |
| `Editor-<versão>-x64-local-setup.exe` | Instalador Inno Setup por usuário (visual preto e branco, fonte Inter) com aplicativo, runtime, documentação, licenças e fontes do Editor |
| `Editor-<versão>-source.zip` | Código-fonte completo do Editor (`apps`, `src`, `ui`, `tests`, `scripts`, `packaging`, `docs`, `.github`, além de `README.md`, `CONTRIBUTING.md`, `SECURITY.md`, `LICENSE` e `NOTICE`) e `SOURCE-MANIFEST.json` |
| `Editor-<versão>-open-source-candidate.zip` | Conjunto completo de redistribuição: instalador, fontes do Editor, documentação, `RELEASE-MANIFEST.json`, `third-party-sources/` e, quando existir, `validation-report.json` |
| `Editor-<versão>-windows-validation.zip` | Kit independente de aceite para executar em Windows limpo sem toolchain |
| `package-manifest.json` | Inventário de todos os arquivos empacotados com SHA-256 e metadados reais do FFmpeg |
| `validation-report.json` (opcional) | Relatório de auditoria vinculado ao hash de um instalador específico. Nenhum script o gera: é produzido manualmente após a validação e deve ser refeito sempre que o instalador mudar; `create_distribution.py` recusa um relatório de outro instalador |
| Arquivos `.sha256` | Somas SHA-256 correspondentes a cada pacote/instalador |

> Sempre confira a integridade utilizando os arquivos `.sha256` e
> `RELEASE-MANIFEST.json` distribuídos junto à entrega.

## Conteúdo e licenças

- **Editor:** `GPL-3.0-or-later` (`LICENSE` e `NOTICE`).
- **FFmpeg:** build compartilhado declarado como `GPL version 3 or later` em
  `package-manifest.json`.
- **Qt 6.8.3 e bibliotecas MSYS2:** mantêm suas licenças originais, com textos
  integrais em `packaging/licenses/`, SBOM do Qt e inventário completo em
  `packaging/third-party-inventory.json` (78 pacotes fonte correspondendo às
  DLLs empacotadas e módulos Qt).
- **Fonte Inter:** licença SIL OFL (`ui/qml/fonts/OFL.txt`), usada na interface do aplicativo e na do instalador (carregada apenas durante a instalação, sem instalá-la no Windows).
- **Runtimes Microsoft / D3DCompiler:** arquivos redistribuíveis de sistema sob
  seus próprios termos.

Preserve `third-party-sources/` e os avisos de licença ao redistribuir os
binários do Editor.

## Gerar os artefatos

Os artefatos são gerados localmente, sem caminhos fixos; defina as variáveis de
ambiente descritas em [Compilar](COMPILAR.md). Em ordem: `package_windows.py`,
`scripts/test_installer.ps1` e `create_distribution.py`. O instalador exige
Inno Setup 6.6 ou superior (o release automático usa 6.7.3).

## Instalação e remoção

- O assistente segue o tema do Windows, em preto e branco: branco no tema claro e preto no tema escuro.
- A instalação é **por usuário** (`%LOCALAPPDATA%\Programs\Editor`), sem exigir
  elevação administrativa nem dependências de toolchain.
- O desinstalador remove o aplicativo e o registro de instalação sem apagar
  projetos do usuário ou configurações salvas.
- Por decisão do projeto, o instalador open source não utiliza certificado
  Authenticode comercial; o SmartScreen do Windows pode exibir aviso na primeira
  execução. A autenticidade é verificada pelos arquivos `.sha256` e, quando o
  atualizador remoto estiver configurado, por assinatura Ed25519 do manifesto.

## Critérios para liberação pública ampla

Embora o build, a suíte automatizada, o empacotamento e o ciclo de instalador
estejam validados no host de desenvolvimento com ambiente isolado, permanecem
etapas humanas/externas recomendadas antes de declarar suporte amplo:

1. Executar o kit `Editor-<versão>-windows-validation.zip` em uma máquina/VM
   **Windows limpa** independente do ambiente de desenvolvimento.
2. Concluir avaliação auditiva humana de amostras exportadas.
3. Validar fisicamente em placas AMD/Intel e GPUs com encoder AV1 em hardware
   antes de reivindicar suporte específico nesses equipamentos.
4. O atualizador remoto está configurado para `Pinho47/editor`, com a chave
   pública Ed25519 em `packaging/release-settings.json` (veja abaixo).

## Publicar uma atualização

Instalações feitas a partir da 0.1.2 verificam a última release do GitHub e
se atualizam sozinhas. Para publicar uma versão nova:

1. Subir a versão em `CMakeLists.txt`, `vcpkg.json` e `packaging/editor.iss`.
2. Compilar com `-DEDITOR_ENABLE_UPDATES=ON`, `-DEDITOR_UPDATE_REPOSITORY=Pinho47/editor`,
   `-DEDITOR_UPDATE_PUBLIC_KEY=<chave pública>` e `-DEDITOR_SODIUM_DLL=<libsodium.dll>`.
3. Gerar o instalador com `scripts/package_windows.py --candidate` (ele inclui
   `editor-update-helper.exe` e `libsodium.dll` quando o atualizador está ligado).
4. Copiar o instalador para `dist/release/Editor-<versão>-x64-setup.exe` e assinar:
   `EDITOR_UPDATE_SIGNING_KEY=<chave privada> python scripts/update_manifest.py --sodium <libsodium.dll> --installer dist/release/Editor-<versão>-x64-setup.exe --version <versão> --public-key <chave pública>`.
5. Criar a tag `v<versão>` e a release com o instalador, `update-manifest.json`
   e `update-manifest.sig` (o atualizador exige esses três nomes e ignora os demais).
6. Anexar também `Editor-<versão>-third-party-sources.zip`, com as fontes de
   `dist/third-party-sources/` e `packaging/third-party-inventory.json` (como
   `SOURCE-INVENTORY.json`), para cumprir a GPL/LGPL das bibliotecas distribuídas.

A chave privada fica fora do repositório e nunca deve ser publicada. Sem ela
não é possível publicar atualizações que as instalações aceitem.
