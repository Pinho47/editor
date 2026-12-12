# Compilar, testar e empacotar

## Dependências

- Windows x64, MSVC com suporte a C++20 e Windows SDK.
- CMake 3.21 ou superior e Ninja.
- Qt 6.8.3 (`Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`, `Concurrent`,
  `Network` e `Test`).
- FFmpeg compartilhado (headers, DLLs e import libs MSVC para `avformat`,
  `avcodec`, `avutil`, `swscale` e `swresample`, além das DLLs de runtime).
- Python 3.12+ com `pefile` (`scripts/requirements-packaging.txt`) para empacotar.
- Inno Setup 6.6 ou superior (`ISCC.exe`; testado com 6.7.3) para gerar o instalador Windows.

## Variáveis de ambiente

Os scripts não assumem caminhos fixos. Defina as variáveis abaixo (ou passe os
parâmetros equivalentes de cada script) conforme a sua instalação:

| Variável | Uso |
| --- | --- |
| `EDITOR_QT_DIR` | Qt 6.8.3 `msvc2022_64` (obrigatória em `build.ps1` e empacotamento) |
| `EDITOR_FFMPEG_DIR` ou `FFMPEG_ROOT` | FFmpeg compartilhado (obrigatória) |
| `EDITOR_VS_VARS` | `vcvars64.bat`; se ausente, o Visual Studio é localizado com `vswhere` |
| `EDITOR_CMAKE_DIR`, `EDITOR_NINJA_DIR` | Pastas do CMake e do Ninja, se não estiverem no `PATH` |
| `EDITOR_RUNTIME_DIR` | Pasta opcional com DLLs de runtime adicionais |
| `EDITOR_PYTHON` | Python a usar no CMake (opcional) |
| `EDITOR_MSVC_REDIST` | `VC\Redist\MSVC` para empacotar (detectado via `vswhere`) |
| `EDITOR_SOURCE_CACHE`, `EDITOR_ZSTD` | Pacotes MSYS2 e `zstd`, usados por `collect_third_party_sources.py` |

```powershell
$env:EDITOR_QT_DIR = 'C:\deps\Qt\6.8.3\msvc2022_64'
$env:EDITOR_FFMPEG_DIR = 'C:\deps\ffmpeg'
```

## Build limpo e testes locais

O script `scripts/build.ps1` configura a página de código UTF-8 (`chcp 65001`)
antes de invocar CMake e Ninja para preservar a rastreabilidade de headers no
MSVC (`/showIncludes`), e aceita os parâmetros `-Config`, `-BuildDir`,
`-FFmpegDir`, `-VsVars`, `-CMakeDir`, `-NinjaDir`, `-QtDir`,
`-PythonExecutable`, `-Jobs`, `-Clean`, `-RunTests`, `-Deploy` e `-Launch`.

```powershell
# Build limpo em build/Release
.\scripts\build.ps1 -Config Release -Clean

# Executar suíte completa (incluindo áudio físico WASAPI)
# Ajuste os caminhos para a sua instalação de Qt, FFmpeg e runtimes
$env:PATH = "C:\deps\Qt\6.8.3\msvc2022_64\bin;C:\deps\ffmpeg\bin;" + $env:PATH
$env:EDITOR_TEST_ALLOW_AUDIO_OUTPUT = '1'
ctest --test-dir build/Release --output-on-failure -j 1
```

Caso algum aplicativo em primeiro plano dispute o foco nativo durante
`TestPointerInteraction`, `TestWorkspaceDesign_*` ou `TestMainWindowUi`,
feche janelas concorrentes e reexecute o teste afetado com `-R <nome>`.

### Testes Python (manifesto e Ed25519)

```powershell
$env:EDITOR_TEST_SODIUM_DLL = (Resolve-Path 'build\tools\libsodium.dll').Path
python -m unittest discover -s tests/python -v
```

### Cobertura estática da API do ViewModel

```powershell
python scripts/check_viewmodel_api_coverage.py
```

## Configuração portável (qualquer máquina)

Em um Developer PowerShell do Visual Studio, ajuste os caminhos das dependências
(ou defina a variável de ambiente `FFMPEG_ROOT`):

```powershell
cmake -S . -B build/Release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/deps/Qt/6.8.3/msvc2022_64 -DFFMPEG_ROOT=C:/deps/ffmpeg
cmake --build build/Release --parallel 4
$env:PATH = 'C:/deps/Qt/6.8.3/msvc2022_64/bin;C:/deps/ffmpeg/bin;' + $env:PATH
$env:QT_QPA_PLATFORM_PLUGIN_PATH = 'C:/deps/Qt/6.8.3/msvc2022_64/plugins/platforms'
ctest --test-dir build/Release --output-on-failure -j 1
```

Para compilar somente o executável sem os testes, adicione `-DBUILD_TESTING=OFF`.
O executável principal é gerado em `build/Release/bin/editor.exe`.

## Gerar o conjunto de redistribuição

Com o build `build/Release` compilado, as DLLs verificadas presentes em
`build/_audit/verified-runtime` e os fontes de terceiros em
`dist/third-party-sources` (ou re-coletados via `collect_third_party_sources.py`):

```powershell
python -m pip install -r scripts/requirements-packaging.txt
python scripts/package_windows.py --candidate --build-dir build/Release
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/test_installer.ps1 -AuditDir "$PWD\build\_audit\installer-verification"
python scripts/create_distribution.py
```

O instalador (`packaging/editor.iss`) usa o estilo `windows11` do Inno Setup, em
preto e branco, e carrega a fonte Inter em tempo de execução. As imagens do
assistente e o ícone são gerados por `python scripts/generate_branding.py`
(requer Pillow). `collect_third_party_sources.py` usa `EDITOR_SOURCE_CACHE` e
`zstd`. O `validation-report.json` não é gerado por nenhum script; sem ele o
pacote é montado sem relatório de validação.

Para mais detalhes sobre o conteúdo entregue e validação independente, consulte
[Distribuição](DISTRIBUICAO.md).
