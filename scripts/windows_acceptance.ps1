# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [Parameter(Mandatory = $true)]
    [string]$PackageDirectory,
    [ValidateSet('Integrity', 'InstallCycle')]
    [string]$Mode = 'Integrity'
)
$ErrorActionPreference = 'Stop'
$packageRoot = [IO.Path]::GetFullPath($PackageDirectory).TrimEnd('\')
if (-not (Test-Path -LiteralPath $packageRoot -PathType Container)) { throw 'Extract the complete distribution first.' }
$auditRoot = Join-Path ([IO.Path]::GetTempPath()) ('Editor-Validation-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $auditRoot | Out-Null
$reportPath = Join-Path $auditRoot 'acceptance-results.json'
$report = [ordered]@{
    schema = 1; mode = $Mode; status = 'running'; version = ''; installer_sha256 = ''
    windows_version = (Get-CimInstance Win32_OperatingSystem).Version
    integrity = $false; install = $null; reinstall = $null; uninstall = $null
    projects_preserved = $null; isolated_runtime_smoke = $null
    independent_clean_windows_confirmed_by_human = $null
    human_listening = $null; manual_ui_acceptance = $null; production_ready = $false
}
function Save-Report {
    $report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $reportPath -Encoding UTF8
}
function Child-Path([string]$Base, [string]$Relative) {
    $prefix = [IO.Path]::GetFullPath($Base).TrimEnd('\') + '\'
    $path = [IO.Path]::GetFullPath((Join-Path $Base $Relative))
    if (-not $path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { throw "Manifest path escaped its root: $Relative" }
    return $path
}
function Verify-Hash([string]$Path, [string]$Expected) {
    if ($Expected -notmatch '^[a-fA-F0-9]{64}$' -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Missing file or invalid expected hash: $Path"
    }
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Expected) { throw "SHA256 mismatch: $Path" }
}
try {
    $manifest = Get-Content -LiteralPath (Join-Path $packageRoot 'RELEASE-MANIFEST.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($manifest.version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid distribution version.' }
    $report.version = $manifest.version
    $installer = Child-Path $packageRoot ('Editor-' + $manifest.version + '-x64-local-setup.exe')
    Verify-Hash $installer $manifest.installer_sha256
    $report.installer_sha256 = $manifest.installer_sha256
    Verify-Hash (Child-Path $packageRoot ('Editor-' + $manifest.version + '-source.zip')) $manifest.application_source_sha256
    foreach ($entry in $manifest.documentation_files.PSObject.Properties) {
        Verify-Hash (Child-Path $packageRoot $entry.Name) $entry.Value
    }
    if ($manifest.validation_report_sha256) {
        Verify-Hash (Child-Path $packageRoot 'validation-report.json') $manifest.validation_report_sha256
        $receipt = Get-Content -LiteralPath (Join-Path $packageRoot 'validation-report.json') -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($receipt.installer_sha256 -ne $manifest.installer_sha256) { throw 'Validation receipt belongs to another installer.' }
    }
    $inventory = Get-Content -LiteralPath (Join-Path $packageRoot 'third-party-sources/SOURCE-INVENTORY.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    if (-not $inventory.collection_complete -or $inventory.errors.Count -gt 0) { throw 'Incomplete corresponding-source inventory.' }
    foreach ($source in $inventory.sources) {
        Verify-Hash (Child-Path (Join-Path $packageRoot 'third-party-sources') $source.filename) $source.sha256
    }
    $report.integrity = $true
    Save-Report
    if ($Mode -eq 'InstallCycle') {
        if (-not [Environment]::Is64BitOperatingSystem) { throw 'The application requires a 64-bit Windows system.' }
        $registryKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{2BB5BB88-BCDA-4368-B727-E8542D58ED72}_is1'
        if (Test-Path -LiteralPath $registryKey) { throw 'An Editor installation already exists; refusing to replace it.' }
        $installRoot = Join-Path $auditRoot 'Editor'
        function Run-Setup([string]$LogName) {
            $setupArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/SP-', '/TASKS=',
                ('/DIR="' + $installRoot + '"'), ('/LOG="' + (Join-Path $auditRoot $LogName) + '"'))
            $process = Start-Process -FilePath $installer -ArgumentList $setupArgs -WindowStyle Hidden -Wait -PassThru
            if ($process.ExitCode -ne 0) { throw "Installer failed: $($process.ExitCode)" }
        }
        function Verify-Runtime {
            foreach ($entry in $manifest.runtime_files.PSObject.Properties) {
                Verify-Hash (Child-Path $installRoot $entry.Name) $entry.Value
            }
            if (Get-ChildItem -LiteralPath $installRoot -Filter 'Test*.exe' -File) { throw 'Test executable in runtime package.' }
        }
        function Run-Smoke {
            $info = [Diagnostics.ProcessStartInfo]::new()
            $info.FileName = Join-Path $installRoot 'editor.exe'
            $info.Arguments = '--smoke'
            $info.WorkingDirectory = $auditRoot
            $info.UseShellExecute = $false
            $info.CreateNoWindow = $true
            $info.RedirectStandardOutput = $true
            $info.RedirectStandardError = $true
            foreach ($key in @($info.EnvironmentVariables.Keys)) {
                if ($key -match '^(QT_|QML|EDITOR_TEST_)') { $info.EnvironmentVariables.Remove($key) }
            }
            $info.EnvironmentVariables['PATH'] = "$installRoot;$env:SystemRoot\System32;$env:SystemRoot"
            $process = [Diagnostics.Process]::Start($info)
            $stdout = $process.StandardOutput.ReadToEndAsync()
            $stderr = $process.StandardError.ReadToEndAsync()
            if (-not $process.WaitForExit(30000)) { $process.Kill(); throw 'Installed smoke timed out.' }
            $log = $stdout.GetAwaiter().GetResult() + $stderr.GetAwaiter().GetResult()
            $log | Add-Content -LiteralPath (Join-Path $auditRoot 'smoke.log') -Encoding UTF8
            if ($process.ExitCode -ne 0 -or $log -notmatch 'QML carregado com sucesso' -or $log -match 'ReferenceError|TypeError|failed to load') {
                throw "Installed smoke failed: $($process.ExitCode): $log"
            }
        }
        Run-Setup 'install.log'
        Verify-Runtime
        Run-Smoke
        $report.install = $true
        $report.isolated_runtime_smoke = $true
        Save-Report
        $inside = Join-Path $installRoot 'preserved-user-project.editorproj'
        $outside = Join-Path $auditRoot 'preserved-external-project.editorproj'
        '{"audit":"preserve"}' | Set-Content -LiteralPath $inside -Encoding UTF8
        Copy-Item -LiteralPath $inside -Destination $outside
        $projectHash = (Get-FileHash -LiteralPath $inside -Algorithm SHA256).Hash
        Run-Setup 'reinstall.log'
        Verify-Runtime
        Run-Smoke
        Verify-Hash $inside $projectHash
        $report.reinstall = $true
        Save-Report
        $uninstallArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="' + (Join-Path $auditRoot 'uninstall.log') + '"'))
        $process = Start-Process -FilePath (Join-Path $installRoot 'unins000.exe') -ArgumentList $uninstallArgs -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "Uninstaller failed: $($process.ExitCode)" }
        if ((Test-Path -LiteralPath (Join-Path $installRoot 'editor.exe')) -or (Test-Path -LiteralPath $registryKey)) { throw 'Application or registry entry survived uninstall.' }
        Verify-Hash $inside $projectHash
        Verify-Hash $outside $projectHash
        $report.uninstall = $true
        $report.projects_preserved = $true
        $report.runtime_files_verified = @($manifest.runtime_files.PSObject.Properties).Count
    }
    $report.status = 'passed'
    Save-Report
    Write-Output "PASS: $Mode. Evidence: $reportPath"
    Write-Output 'Clean Windows confirmation, listening and manual UI acceptance remain human steps; no production clearance was granted.'
} catch {
    $report.status = 'failed'
    $report.error = $_.Exception.Message
    Save-Report
    Write-Error "Validation failed. Evidence: $reportPath. $($_.Exception.Message)"
    exit 1
}
