# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [string]$MediaPath = "",
    [ValidateRange(860, 1920)]
    [int]$WindowWidth = 1280,
    [ValidateRange(560, 1080)]
    [int]$WindowHeight = 720
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent $PSScriptRoot
$BinDir = Join-Path $RootDir "build\$Config\bin"
$OutputDir = Join-Path $RootDir "build\$Config"
if (-not $env:EDITOR_QT_DIR -or -not $env:EDITOR_FFMPEG_DIR) {
    throw "Defina EDITOR_QT_DIR e EDITOR_FFMPEG_DIR (veja docs/COMPILAR.md)."
}
$QtBin = Join-Path $env:EDITOR_QT_DIR "bin"
$FFmpegBin = Join-Path $env:EDITOR_FFMPEG_DIR "bin"

$SyntheticBench = Join-Path $BinDir "PreviewPresentationBench.exe"
$PlaybackBench = Join-Path $BinDir "PreviewPlaybackPresentationBench.exe"
$MainWindowBench = Join-Path $BinDir "PreviewMainWindowPresentationBench.exe"
$SyntheticImage = Join-Path $OutputDir "preview-scenegraph.png"
$PlaybackImage = Join-Path $OutputDir "preview-playback-scenegraph.png"
$MainWindowImage = Join-Path $OutputDir "preview-main-window.png"

if (-not [string]::IsNullOrWhiteSpace($MediaPath)) {
    if (-not (Test-Path -LiteralPath $MediaPath -PathType Leaf)) {
        throw "Preview input media not found: $MediaPath"
    }
    $ResolvedMediaPath = (Resolve-Path -LiteralPath $MediaPath).Path
    $MediaName = [System.IO.Path]::GetFileNameWithoutExtension($ResolvedMediaPath)
    $MainWindowImage = Join-Path $OutputDir "preview-main-$MediaName.png"
}

foreach ($Executable in @($SyntheticBench, $PlaybackBench, $MainWindowBench)) {
    if (-not (Test-Path -LiteralPath $Executable)) {
        throw "Preview benchmark not found: $Executable. Build the $Config configuration first."
    }
}

$env:PATH = "$QtBin;$FFmpegBin;$env:PATH"

Write-Host "[Preview] Measuring Qt Quick texture upload and presentation..."
& $SyntheticBench $SyntheticImage
if ($LASTEXITCODE -ne 0) {
    throw "Synthetic scene-graph benchmark failed with exit code $LASTEXITCODE"
}

Write-Host "[Preview] Measuring decoded playback in full, 1/2, and 1/4 quality..."
& $PlaybackBench $PlaybackImage
if ($LASTEXITCODE -ne 0) {
    throw "Decoded playback presentation benchmark failed with exit code $LASTEXITCODE"
}

Write-Host "[Preview] Measuring decoded playback inside the complete Main.qml window..."
$PreviousMediaPath = $env:EDITOR_PREVIEW_BENCH_MEDIA
$PreviousWindowWidth = $env:EDITOR_PREVIEW_BENCH_WINDOW_WIDTH
$PreviousWindowHeight = $env:EDITOR_PREVIEW_BENCH_WINDOW_HEIGHT
$MainWindowExitCode = 0
try {
    $env:EDITOR_PREVIEW_BENCH_WINDOW_WIDTH = [string]$WindowWidth
    $env:EDITOR_PREVIEW_BENCH_WINDOW_HEIGHT = [string]$WindowHeight
    if (-not [string]::IsNullOrWhiteSpace($MediaPath)) {
        $env:EDITOR_PREVIEW_BENCH_MEDIA = $ResolvedMediaPath
    }
    & $MainWindowBench $MainWindowImage
    $MainWindowExitCode = $LASTEXITCODE
}
finally {
    if ([string]::IsNullOrWhiteSpace($PreviousMediaPath)) {
        Remove-Item Env:EDITOR_PREVIEW_BENCH_MEDIA -ErrorAction SilentlyContinue
    } else {
        $env:EDITOR_PREVIEW_BENCH_MEDIA = $PreviousMediaPath
    }
    if ([string]::IsNullOrWhiteSpace($PreviousWindowWidth)) {
        Remove-Item Env:EDITOR_PREVIEW_BENCH_WINDOW_WIDTH -ErrorAction SilentlyContinue
    } else {
        $env:EDITOR_PREVIEW_BENCH_WINDOW_WIDTH = $PreviousWindowWidth
    }
    if ([string]::IsNullOrWhiteSpace($PreviousWindowHeight)) {
        Remove-Item Env:EDITOR_PREVIEW_BENCH_WINDOW_HEIGHT -ErrorAction SilentlyContinue
    } else {
        $env:EDITOR_PREVIEW_BENCH_WINDOW_HEIGHT = $PreviousWindowHeight
    }
}
if ($MainWindowExitCode -ne 0) {
    throw "Full editor preview presentation benchmark failed with exit code $MainWindowExitCode"
}

Write-Host "[Preview] Captures: $SyntheticImage, $PlaybackImage and $MainWindowImage"
