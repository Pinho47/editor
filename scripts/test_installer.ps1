# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [string]$Installer = "",
    [string]$AuditDir = ""
)
$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
if (-not $Installer) { $Installer = Join-Path $projectRoot 'dist\Editor-0.1.0-x64-local-setup.exe' }
if (-not $AuditDir) { $AuditDir = Join-Path $projectRoot 'build\_audit\installation' }
$Installer = [IO.Path]::GetFullPath($Installer)
$AuditDir = [IO.Path]::GetFullPath($AuditDir)
$allowedRoot = [IO.Path]::GetFullPath((Join-Path $projectRoot 'build\_audit')) + [IO.Path]::DirectorySeparatorChar
if (-not $AuditDir.StartsWith($allowedRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Installer tests must run inside build\_audit.'
}
$installRoot = Join-Path $AuditDir 'Editor'
$registryKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{2BB5BB88-BCDA-4368-B727-E8542D58ED72}_is1'
if (Test-Path -LiteralPath $registryKey) { throw 'An Editor installation already exists. Refusing to replace it during testing.' }
if (Test-Path -LiteralPath $installRoot) { throw 'Audit install directory already exists. Use a new audit directory.' }
New-Item -ItemType Directory -Path $AuditDir -Force | Out-Null
$results = [Collections.Generic.List[string]]::new()

$manifest = Get-Content -LiteralPath (Join-Path $projectRoot 'dist\package-manifest.json') -Raw | ConvertFrom-Json

function Run-Setup([string]$LogName, [string]$TargetDir = '') {
    if (-not $TargetDir) { $TargetDir = $installRoot }
    $setupArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/SP-', '/TASKS=',
        ('/DIR="' + $TargetDir + '"'), ('/LOG="' + (Join-Path $AuditDir $LogName) + '"'))
    $process = Start-Process -FilePath $Installer -ArgumentList $setupArgs -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Installer exit code: $($process.ExitCode)" }
}

function Verify-Package([string]$TargetDir = '') {
    if (-not $TargetDir) { $TargetDir = $installRoot }
    foreach ($entry in $manifest.files.PSObject.Properties) {
        $target = Join-Path $TargetDir $entry.Name
        if (-not (Test-Path -LiteralPath $target -PathType Leaf)) { throw "Missing installed file: $($entry.Name)" }
        if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $entry.Value) {
            throw "Installed hash mismatch: $($entry.Name)"
        }
    }
    if (Get-ChildItem -LiteralPath $TargetDir -Filter 'Test*.exe' -File) { throw 'Test executables were packaged' }
}

function Run-IsolatedSmoke {
    $startInfo = [Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = Join-Path $installRoot 'editor.exe'
    $startInfo.Arguments = '--smoke'
    $startInfo.WorkingDirectory = $env:TEMP
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    foreach ($key in @($startInfo.EnvironmentVariables.Keys)) {
        if ($key -match '^(QT_|QML|EDITOR_TEST_)') { $startInfo.EnvironmentVariables.Remove($key) }
    }
    $startInfo.EnvironmentVariables['PATH'] = "$installRoot;$env:SystemRoot\System32;$env:SystemRoot"
    $process = [Diagnostics.Process]::Start($startInfo)
    $output = $process.StandardOutput.ReadToEndAsync()
    $errors = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit(30000)) { $process.Kill(); throw 'Installed smoke timeout' }
    $log = $output.GetAwaiter().GetResult() + $errors.GetAwaiter().GetResult()
    $log | Add-Content -LiteralPath (Join-Path $AuditDir 'installed-smoke.log') -Encoding utf8
    if ($process.ExitCode -ne 0 -or $log -notmatch 'QML carregado com sucesso' -or $log -match 'ReferenceError|TypeError|failed to load') {
        throw "Installed runtime failed: $($process.ExitCode): $log"
    }
}

Run-Setup 'install.log'
Verify-Package
Run-IsolatedSmoke
$results.Add('PASS: install, all manifest SHA256 hashes, isolated runtime from unrelated working directory')
$insideProject = Join-Path $installRoot 'user-preservation-test.editorproj'
$outsideProject = Join-Path $AuditDir 'external-user-project.editorproj'
'{"audit":"preserve"}' | Set-Content -LiteralPath $insideProject -Encoding utf8
Copy-Item -LiteralPath $insideProject -Destination $outsideProject
$projectHash = (Get-FileHash -LiteralPath $insideProject).Hash
Run-Setup 'reinstall.log'
Verify-Package
Run-IsolatedSmoke
if ((Get-FileHash -LiteralPath $insideProject).Hash -ne $projectHash) { throw 'Reinstall changed a user project' }
$results.Add('PASS: reinstall, runtime and preservation of a user project')
$uninstallArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="' + (Join-Path $AuditDir 'uninstall.log') + '"'))
$process = Start-Process -FilePath (Join-Path $installRoot 'unins000.exe') -ArgumentList $uninstallArgs -WindowStyle Hidden -Wait -PassThru
if ($process.ExitCode -ne 0) { throw "Uninstaller exit code: $($process.ExitCode)" }
if (Test-Path -LiteralPath (Join-Path $installRoot 'editor.exe')) { throw 'Editor executable survived uninstall' }
if (Test-Path -LiteralPath (Join-Path $installRoot 'editor-installation.ini')) { throw 'editor-installation.ini survived uninstall' }
if (Test-Path -LiteralPath $registryKey) { throw 'Uninstall registry entry survived' }
foreach ($entry in $manifest.files.PSObject.Properties) {
    $leftover = Join-Path $installRoot $entry.Name
    if (Test-Path -LiteralPath $leftover) { throw "Packaged file survived uninstall: $($entry.Name)" }
}
$remainingFiles = @(Get-ChildItem -LiteralPath $installRoot -Recurse -File | ForEach-Object { [IO.Path]::GetFullPath($_.FullName) })
if ($remainingFiles.Count -ne 1 -or $remainingFiles[0] -ne [IO.Path]::GetFullPath($insideProject)) {
    throw "Unexpected files remained after uninstall: $($remainingFiles -join ', ')"
}
foreach ($path in @($insideProject, $outsideProject)) {
    if ((Get-FileHash -LiteralPath $path).Hash -ne $projectHash) { throw 'Uninstall changed a user project' }
}
$results.Add('PASS: uninstall removed application, ini and registry entry; internal and external user projects preserved')

$cleanInstallRoot = Join-Path $AuditDir 'EditorClean'
Run-Setup 'clean-install.log' $cleanInstallRoot
Verify-Package $cleanInstallRoot
$cleanUninstallArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="' + (Join-Path $AuditDir 'clean-uninstall.log') + '"'))
$process = Start-Process -FilePath (Join-Path $cleanInstallRoot 'unins000.exe') -ArgumentList $cleanUninstallArgs -WindowStyle Hidden -Wait -PassThru
if ($process.ExitCode -ne 0) { throw "Clean uninstaller exit code: $($process.ExitCode)" }
if (Test-Path -LiteralPath $cleanInstallRoot) { throw "Clean install folder was not completely removed: $cleanInstallRoot" }
if (Test-Path -LiteralPath $registryKey) { throw 'Uninstall registry entry survived clean cycle' }
$results.Add('PASS: clean install/uninstall completely removed the installation directory')
$results.Add('LIMITATION: same Windows host with restricted environment; not a clean Windows VM')
$results | Set-Content -LiteralPath (Join-Path $AuditDir 'results.txt') -Encoding utf8
$results
