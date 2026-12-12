# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

param([switch]$ReleaseBuild)
$ErrorActionPreference = 'Stop'
$reviewRoot = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $reviewRoot
$dependencyCommit = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
$dependencyRoot = Join-Path $reviewRoot 'build/dependencies/vcpkg'
if (-not (Test-Path -LiteralPath "$dependencyRoot/.git")) {
    git clone https://github.com/microsoft/vcpkg.git $dependencyRoot
    if ($LASTEXITCODE -ne 0) { throw 'vcpkg clone failed' }
}
git -C $dependencyRoot checkout --detach $dependencyCommit
if ($LASTEXITCODE -ne 0) { throw 'Pinned vcpkg checkout failed' }
& "$dependencyRoot/bootstrap-vcpkg.bat" -disableMetrics
if ($LASTEXITCODE -ne 0) { throw 'vcpkg bootstrap failed' }
& "$dependencyRoot/vcpkg.exe" install --triplet x64-windows --binarysource=clear --x-install-root="$reviewRoot/build/dependencies/installed" --downloads-root="$reviewRoot/build/dependencies/downloads"
if ($LASTEXITCODE -ne 0) { throw 'Dependency build failed' }
python -m pip install aqtinstall==3.3.0 pefile==2024.8.26
if ($LASTEXITCODE -ne 0) { throw 'Build tools installation failed' }
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O "$reviewRoot/build/dependencies/Qt"
if ($LASTEXITCODE -ne 0) { throw 'Qt installation failed' }
$qtRoot = "$reviewRoot/build/dependencies/Qt/6.8.3/msvc2022_64"
$ffmpegRoot = "$reviewRoot/build/dependencies/installed/x64-windows"
$releaseSettings = Get-Content packaging/release-settings.json -Raw | ConvertFrom-Json
$configureArgs = @('-S', '.', '-B', 'build/CI', '-G', 'Visual Studio 17 2022', '-A', 'x64',
    "-DCMAKE_PREFIX_PATH=$qtRoot", "-DFFMPEG_ROOT=$ffmpegRoot", "-DEDITOR_SODIUM_DLL=$ffmpegRoot/bin/libsodium.dll")
if ($ReleaseBuild) {
    if ($releaseSettings.repository -ne $env:GITHUB_REPOSITORY -or -not $releaseSettings.publicKey) { throw 'Configure official repository and public key before release' }
    $configureArgs += @('-DEDITOR_ENABLE_UPDATES=ON', "-DEDITOR_UPDATE_REPOSITORY=$($releaseSettings.repository)", "-DEDITOR_UPDATE_PUBLIC_KEY=$($releaseSettings.publicKey)")
}
cmake @configureArgs
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
cmake --build build/CI --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
$binaryRoot = "$reviewRoot/build/CI/bin/Release"
if (-not (Test-Path -LiteralPath $binaryRoot)) { throw 'Release binary directory missing' }
Copy-Item "$ffmpegRoot/bin/*.dll" $binaryRoot -Force
Copy-Item "$qtRoot/bin/Qt6Test.dll" $binaryRoot -Force
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$visualStudio = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$crt = Get-ChildItem "$visualStudio/VC/Redist/MSVC" -Directory | Sort-Object Name -Descending | ForEach-Object {
    Get-ChildItem "$($_.FullName)/x64/Microsoft.VC*.CRT" -Directory -ErrorAction SilentlyContinue
} | Select-Object -First 1
if (-not $crt) { throw 'Redistributable MSVC runtime missing' }
Copy-Item "$($crt.FullName)/*.dll" $binaryRoot -Force
& "$qtRoot/bin/windeployqt.exe" --release --qmldir "$reviewRoot/ui/qml" "$binaryRoot/editor.exe"
if ($LASTEXITCODE -ne 0) { throw 'Qt deployment failed' }
& "$binaryRoot/editor-update-helper.exe" --self-test
if ($LASTEXITCODE -ne 0) { throw 'Real Ed25519 self-test failed' }
& "$binaryRoot/editor.exe" --update-self-test
if ($LASTEXITCODE -ne 0) { throw 'Updater TLS/crypto self-test failed' }
$env:PATH = "$binaryRoot;$qtRoot/bin;$env:PATH"
$env:QT_QUICK_BACKEND = 'software'
ctest --test-dir build/CI -C Release --output-on-failure -E 'TestAudioPlayer|TestPointerInteraction|TestWorkspaceDesign|TestMainWindowUi|TestPreviewTextInteraction|TestMainWindowGpuPreview|TestGpuExport|TestPreviewBench'
if ($LASTEXITCODE -ne 0) { throw 'CI tests failed' }
$env:EDITOR_TEST_SODIUM_DLL = "$binaryRoot/libsodium.dll"
python -m unittest discover -s tests/python -v
if ($LASTEXITCODE -ne 0) { throw 'Release tooling tests failed' }
