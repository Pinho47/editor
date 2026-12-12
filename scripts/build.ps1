# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [string]$BuildDir = "",
    [string]$FFmpegDir = $(if ($env:EDITOR_FFMPEG_DIR) { $env:EDITOR_FFMPEG_DIR } else { $env:FFMPEG_ROOT }),
    [string]$VsVars = $env:EDITOR_VS_VARS,
    [string]$CMakeDir = $env:EDITOR_CMAKE_DIR,
    [string]$NinjaDir = $env:EDITOR_NINJA_DIR,
    [string]$QtDir = $env:EDITOR_QT_DIR,
    [string]$RuntimeDir = $env:EDITOR_RUNTIME_DIR,
    [string]$PythonExecutable = $env:EDITOR_PYTHON,
    [switch]$ConfigureOnly,
    [switch]$RunTests,
    [switch]$Deploy,
    [switch]$Launch,
    [switch]$Clean,
    [ValidateRange(1, 64)]
    [int]$Jobs = 4
)

$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent $PSScriptRoot
$UsingCustomBuildDir = -not [string]::IsNullOrWhiteSpace($BuildDir)
if ($UsingCustomBuildDir) {
    $BuildDir = [System.IO.Path]::GetFullPath($BuildDir)
} else {
    $BuildDir = Join-Path $RootDir "build\$Config"
}
if ([string]::IsNullOrWhiteSpace($FFmpegDir)) { throw 'Informe -FFmpegDir ou defina EDITOR_FFMPEG_DIR (ou FFMPEG_ROOT).' }
if ([string]::IsNullOrWhiteSpace($QtDir)) { throw 'Informe -QtDir ou defina EDITOR_QT_DIR (ex.: C:\deps\Qt\6.8.3\msvc2022_64).' }
$FFmpegDir = [System.IO.Path]::GetFullPath($FFmpegDir)
$QtDir = [System.IO.Path]::GetFullPath($QtDir)
if ([string]::IsNullOrWhiteSpace($VsVars)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsRoot) { $VsVars = Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat' }
    }
}
if ([string]::IsNullOrWhiteSpace($VsVars) -or -not (Test-Path -LiteralPath $VsVars)) {
    throw 'Visual Studio com ferramentas C++ nao encontrado. Instale-o ou informe -VsVars.'
}
$VsRoot = [System.IO.Path]::GetFullPath((Join-Path (Split-Path -Parent $VsVars) '..\..\..'))
$PythonCMakeArgument = ''
if (-not [string]::IsNullOrWhiteSpace($PythonExecutable)) {
    $PythonExecutable = [System.IO.Path]::GetFullPath($PythonExecutable)
    if (-not (Test-Path -LiteralPath $PythonExecutable -PathType Leaf)) { throw 'PythonExecutable nao encontrado.' }
    $PythonCMakeArgument = ' -DPython3_EXECUTABLE="' + $PythonExecutable + '"'
}

if ($Clean -and $UsingCustomBuildDir) {
    throw "-Clean so pode ser usado com o diretorio de build padrao."
}
if ($Clean -and (Test-Path $BuildDir)) {
    $resolvedBuild = [System.IO.Path]::GetFullPath($BuildDir)
    $allowedBuildRoot = [System.IO.Path]::GetFullPath((Join-Path $RootDir 'build')) + [System.IO.Path]::DirectorySeparatorChar
    if (-not $resolvedBuild.StartsWith($allowedBuildRoot, [System.StringComparison]::OrdinalIgnoreCase)) { throw 'Build cleanup escaped workspace.' }
    foreach ($reviewPath in @((Join-Path $RootDir 'build'), $BuildDir)) {
        if ((Get-Item -LiteralPath $reviewPath).Attributes -band [System.IO.FileAttributes]::ReparsePoint) { throw 'Refusing cleanup through a filesystem link.' }
    }
    Write-Host "[Build] Limpando diretorio de build: $BuildDir..." -ForegroundColor Yellow
    Remove-Item -LiteralPath $BuildDir -Recurse -Force
}

 
$ExtraPath = @($CMakeDir, $NinjaDir, "$($QtDir)\bin", "$($FFmpegDir)\bin", $RuntimeDir) | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
$Env:PATH = ($ExtraPath -join ';') + ";$Env:PATH"
$Env:Qt6_DIR = $QtDir
if (Test-Path -LiteralPath (Join-Path $BuildDir 'build.ninja')) {
    $compilerMetadata = Get-ChildItem -Path (Join-Path $BuildDir 'CMakeFiles/*/CMakeCXXCompiler.cmake') -File -ErrorAction SilentlyContinue
    foreach ($metadata in $compilerMetadata) {
        if ((Get-Content -LiteralPath $metadata.FullName -Encoding UTF8 -Raw) -match 'SHOWINCLUDES_PREFIX.*(?:\u251c|\ufffd)') {
            throw 'Build Ninja com prefixo MSVC corrompido pela pagina de codigo. Use um -BuildDir novo para reconstruir com dependencias de headers confiaveis.'
        }
    }
}

if ($Config -eq "Debug") {
    $DebugRuntimeDirs = @()
    $MsvcRedistRoot = Join-Path $VsRoot "VC\Redist\MSVC"
    if (Test-Path -LiteralPath $MsvcRedistRoot) {
        $MsvcDebugCrt = Get-ChildItem -Path $MsvcRedistRoot -Directory |
            Sort-Object Name -Descending |
            ForEach-Object {
                Get-ChildItem -Path (Join-Path $_.FullName "debug_nonredist\x64\Microsoft.VC*DebugCRT") `
                    -Directory -ErrorAction SilentlyContinue
            } |
            Select-Object -First 1
        if ($MsvcDebugCrt) { $DebugRuntimeDirs += $MsvcDebugCrt.FullName }
    }

    $WindowsKitsBin = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\bin"
    if (Test-Path -LiteralPath $WindowsKitsBin) {
        $UcrtDebugDir = Get-ChildItem -Path $WindowsKitsBin -Directory |
            Sort-Object Name -Descending |
            ForEach-Object {
                $Candidate = Join-Path $_.FullName "x64\ucrt"
                if (Test-Path -LiteralPath (Join-Path $Candidate "ucrtbased.dll")) { $Candidate }
            } |
            Select-Object -First 1
        if ($UcrtDebugDir) { $DebugRuntimeDirs += $UcrtDebugDir }
    }

    if ($DebugRuntimeDirs.Count -gt 0) {
        $Env:PATH = "$($DebugRuntimeDirs -join ';');$Env:PATH"
    }
}

Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host " Editor de Video Desktop Nativo - Sistema de Build MSVC   " -ForegroundColor Cyan
Write-Host " Config: $Config | Qt: 6.8.3 | C++20 | D3D11 | FFmpeg     " -ForegroundColor Cyan
Write-Host "==========================================================" -ForegroundColor Cyan

 
$CmdScript = Join-Path $RootDir "build_temp.cmd"
$CmdLines = @(
    "@echo off",
    "chcp 65001 > nul",
    "call `"$VsVars`"",
    "if errorlevel 1 exit /b 1",
    "cd /d `"$RootDir`"",
    "cmake -S . -B `"$BuildDir`" -G Ninja -DCMAKE_BUILD_TYPE=$Config -DCMAKE_CXX_COMPILER=cl -DCMAKE_PREFIX_PATH=`"$QtDir`" -DFFMPEG_ROOT=`"$FFmpegDir`"$PythonCMakeArgument",
    "if errorlevel 1 exit /b 1"
)

if (-not $ConfigureOnly) {
    $CmdLines += "cmake --build `"$BuildDir`" --parallel $Jobs"
    $CmdLines += "if errorlevel 1 exit /b 1"
}

if ($RunTests) {
    $CmdLines += "ctest --test-dir `"$BuildDir`" --output-on-failure"
    $CmdLines += "if errorlevel 1 exit /b 1"
}

$CmdLines | Out-File -FilePath $CmdScript -Encoding ascii

try {
    & cmd.exe /c $CmdScript
    if ($LASTEXITCODE -ne 0) {
        throw "O processo de build falhou com codigo $LASTEXITCODE"
    }
}
finally {
    if (Test-Path $CmdScript) {
        Remove-Item -Force $CmdScript
    }
}

 
if ($Deploy -or $Launch) {
    $BinDir = Join-Path $BuildDir "bin"
    if (Test-Path $BinDir) {
        Write-Host "[Deploy] Verificando dependencias em $BinDir..." -ForegroundColor Green
        
         
         
         
         
        $DllSourceDirs = @(
            $RuntimeDir,
            (Join-Path $FFmpegDir "bin")
        ) | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
        foreach ($sourceDir in $DllSourceDirs) {
            $files = Get-ChildItem -LiteralPath $sourceDir -Filter "*.dll" -File -ErrorAction SilentlyContinue
            foreach ($dll in $files) {
                $dest = Join-Path $BinDir $dll.Name
                Copy-Item -LiteralPath $dll.FullName -Destination $dest -Force
            }
        }

         
        $EditorExe = Join-Path $BinDir "editor.exe"
        if (Test-Path $EditorExe) {
            $QmlDir = Join-Path $RootDir "ui\qml"
            Write-Host "[Deploy] Rodando windeployqt..." -ForegroundColor Green
            & "$($QtDir)\bin\windeployqt.exe" --qmldir "$QmlDir" "$EditorExe" --no-translations
        }
    }
}

if ($Launch) {
    $EditorExe = Join-Path $BuildDir "bin\editor.exe"
    if (Test-Path $EditorExe) {
        Write-Host "[Launch] Iniciando editor.exe..." -ForegroundColor Green
        $BinDir = Join-Path $BuildDir "bin"
        Start-Process -FilePath $EditorExe -WorkingDirectory $BinDir
    } else {
        Write-Error "Arquivo executavel nao encontrado: $EditorExe"
    }
}

Write-Host "[Build] Concluido com sucesso!" -ForegroundColor Green
