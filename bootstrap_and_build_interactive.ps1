# Copyright 2019-2025 namazso <admin@namazso.eu>
# Copyright 2026 ElektroStudios
# This file is part of OpenHashTab.
#
# OpenHashTab is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# OpenHashTab is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.

# SPDX-License-Identifier: GPL-3.0-or-later
#Requires -Version 5.1
<#
.SYNOPSIS
    Interactively builds selected OpenHashTab architectures and their MSI packages.
.DESCRIPTION
    Run this script from an interactive Windows console. The repository is the
    directory containing this script, regardless of the current directory.
    No Git checkout, pull, or source modification is performed. The official
    build_all.ps1 is adapted in a temporary file for Windows PowerShell 5.1.
    Missing prerequisites may be installed, including user-level WiX extensions.
    WiX and its extensions are provisioned using a temporary NuGet.Config
    with the official NuGet.org feed; existing NuGet settings are not edited.
    Existing tools are reused when
    compatible, and PATH changes are confined to this process and its children.
    An official x64 or ARM64 MSI also requires the x86 shell extension.
    LLVM and WiX installation versions are read from the local CI workflow.
    CMake's minimum version and supported presets are read from the checkout.
    The Windows SDK is selected by its actual files, not a pinned SDK version.
    If required, a stable SDK component is resolved from the selected VS catalog.
    Unsupported upstream formats fail before any dependency installation.
.PARAMETER VisualStudioPath
    Select a particular registered Visual Studio 2022 or newer instance.
.PARAMETER AllowPrerelease
    Permit modifying a prerelease instance if no stable instance is suitable.
    A complete prerelease toolchain can be reused without modification.
.PARAMETER NoVisualStudioChanges
    Do not install or modify any Visual Studio instance.
.PARAMETER NoInstall
    Do not install any missing prerequisites, including WiX extensions.
.PARAMETER NoPause
    Do not pause after a successful build or an error. Option 0 always exits
    immediately. The architecture menu always requires an interactive console.
.NOTES
    Supported host: 64-bit Windows on x64, Windows PowerShell 5.1.
    WinGet is needed only for missing WinGet-managed tools. If unavailable,
    the script tries App Installer registration, then bootstraps the stable
    client with Microsoft's Microsoft.WinGet.Client module from PSGallery.
    This may install the NuGet provider and the module for the current user.
    Windows must support WinGet and AppX/MSIX deployment. Store access is
    not required, but policies and network restrictions must allow setup.
    Visual Studio setup requires an elevated console. Network access is needed
    for missing prerequisites and uncached CMake dependencies.
    A repository path without whitespace is required by the current upstream
    NASM build rules. The script never forces a Visual Studio repair or closes running applications.
#>
[CmdletBinding()]
param(
    [string] $VisualStudioPath = '',
    [switch] $AllowPrerelease,
    [switch] $NoVisualStudioChanges,
    [switch] $NoInstall,
    [switch] $NoPause
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
# Native exit codes are checked explicitly; avoid double handling under PS 7.
$PSNativeCommandUseErrorActionPreference = $false
$exitCode = 1
$skipPause = $false
$originalPath = $env:Path
$originalInclude = [Environment]::GetEnvironmentVariable('INCLUDE', 'Process')
$originalVcTools = [Environment]::GetEnvironmentVariable('OPENHASHTAB_VCTOOLS', 'Process')
$originalSdkRoot = [Environment]::GetEnvironmentVariable('OPENHASHTAB_SDKROOT', 'Process')
$originalSdkVersion = [Environment]::GetEnvironmentVariable('OPENHASHTAB_SDKVERSION', 'Process')
$originalSecurityProtocol = [Net.ServicePointManager]::SecurityProtocol

function Step([string] $Message) {
    Write-Host "`n=== $Message ===" -ForegroundColor Cyan
}

# Only the six displayed digits are accepted. Ctrl+C is input while reading.
function Select-BuildPlatforms {
    if ([Console]::IsInputRedirected) {
        throw 'An interactive console is required for architecture selection.'
    }
    $previousControlC = [Console]::TreatControlCAsInput
    try {
        [Console]::TreatControlCAsInput = $true
        Step 'OpenHashTab - Build architecture'
        Write-Host '[1] x64'
        Write-Host '[2] x86'
        Write-Host '[3] ARM64'
        Write-Host '[4] x64 + x86'
        Write-Host '[5] All architectures'
        Write-Host '[0] Exit'
        Write-Host ''
        Write-Host 'Official x64 and ARM64 installers also require the x86 support DLL.'
        Write-Host 'Only the requested installer architectures will be packaged.'
        Write-Host 'Missing prerequisites may be installed unless -NoInstall is specified.'
        Write-Host 'Select an option [0-5]: ' -ForegroundColor Yellow -NoNewline
        while ($true) {
            $key = [Console]::ReadKey($true)
            if ($key.Modifiers -ne 0) { continue }
            switch -CaseSensitive ($key.KeyChar.ToString()) {
                '0' { Write-Host '0'; return }
                '1' { Write-Host '1'; return @('x64') }
                '2' { Write-Host '2'; return @('x86') }
                '3' { Write-Host '3'; return @('ARM64') }
                '4' { Write-Host '4'; return @('x86','x64') }
                '5' { Write-Host '5'; return @('x86','x64','ARM64') }
            }
        }
    } finally {
        [Console]::TreatControlCAsInput = $previousControlC
    }
}

# Build and packaging targets differ because Package.wxs binds the x86 DLL version
# and embeds that DLL in each official MSI.
function Get-RequiredBuildPlatforms([string[]] $Platforms) {
    foreach ($platform in @('x86','x64','ARM64')) {
        if ($Platforms -contains $platform -or ($platform -eq 'x86' -and ($Platforms -contains 'x64' -or $Platforms -contains 'ARM64'))) {
            $platform
        }
    }
}

function Get-RequiredVcComponents {
    if ($script:BuildPlatforms -contains 'x86' -or $script:BuildPlatforms -contains 'x64') {
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64'
        'Microsoft.VisualStudio.Component.VC.ATL'
    }
    if ($script:BuildPlatforms -contains 'ARM64') {
        'Microsoft.VisualStudio.Component.VC.Tools.ARM64'
        'Microsoft.VisualStudio.Component.VC.ATL.ARM64'
    }
}

# Parse the literal commands used by the current upstream workflow. Do not
# execute YAML, expand workflow expressions, or guess a version on failure.
function Get-UniqueRequirement([string] $Text, [string] $Pattern, [string] $Description) {
    $values = @([regex]::Matches($Text, $Pattern) | ForEach-Object { $_.Groups['value'].Value } | Select-Object -Unique)
    if ($values.Count -ne 1) {
        throw "Cannot determine $Description unambiguously from the local checkout. Review the upstream requirements (found $($values.Count) distinct values)."
    }
    return [string]$values[0]
}

function Read-RepositoryRequirements([string] $RepositoryPath) {
    Step 'Reading requirements from the local repository'
    $workflowPath = Join-Path $RepositoryPath '.github\workflows\ci.yml'
    if (-not (Test-Path -LiteralPath $workflowPath -PathType Leaf)) {
        throw "Missing upstream CI workflow: $workflowPath"
    }
    $workflow = Get-Content -LiteralPath $workflowPath -Raw
    $cmakeSource = Get-Content -LiteralPath (Join-Path $RepositoryPath 'CMakeLists.txt') -Raw
    $upstream = Get-Content -LiteralPath (Join-Path $RepositoryPath 'build_all.ps1') -Raw
    $presets = Get-Content -LiteralPath (Join-Path $RepositoryPath 'CMakePresets.json') -Raw | ConvertFrom-Json

    $script:LlvmVersion = Get-UniqueRequirement $workflow '(?im)^[ \t]*choco[ \t]+install[ \t]+llvm[ \t]+[^\r\n]*?--version(?:=|[ \t]+)["\x27]?(?<value>\d+\.\d+\.\d+)["\x27]?(?=[ \t\r\n]|$)' 'the LLVM CI version'
    $script:WixVersion = Get-UniqueRequirement $workflow '(?im)^[ \t]*dotnet[ \t]+tool[ \t]+install[ \t]+--global[ \t]+wix[ \t]+[^\r\n]*?--version(?:=|[ \t]+)["\x27]?(?<value>\d+\.\d+\.\d+)["\x27]?(?=[ \t\r\n]|$)' 'the WiX CI version'
    $script:CMakeMinimum = [version](Get-UniqueRequirement $cmakeSource '(?im)^[ \t]*cmake_minimum_required[ \t]*\([ \t]*VERSION[ \t]+(?<value>\d+\.\d+(?:\.\d+)?)(?=[ \t)]|\.\.\.)' 'the CMake minimum version')
    $script:UpstreamPowerShellVersion = Get-UniqueRequirement $upstream '(?im)^[ \t]*#Requires[ \t]+-Version[ \t]+(?<value>\d+\.\d+(?:\.\d+)?)[ \t]*(?=\r?$)' 'the upstream PowerShell requirement'
    # The current compatibility adapter has been written for this requirement.
    # A future minimum may reflect additional incompatible PowerShell features.
    if ($script:UpstreamPowerShellVersion -ne '7.4') {
        throw "Upstream requires PowerShell $script:UpstreamPowerShellVersion; the 5.1 compatibility adapter must be reviewed before proceeding."
    }
    $script:LlvmVersionPattern = '\bclang version ' + [regex]::Escape($script:LlvmVersion) + '(?=\s|$|\+|-)'
    $script:LldVersionPattern = '\bLLD ' + [regex]::Escape($script:LlvmVersion) + '(?=\s|$|\+|-)'
    $script:WixVersionPattern = '^' + [regex]::Escape($script:WixVersion) + '(?=\s|$|\+|-)'

    $extensionLines = @([regex]::Matches($workflow, '(?im)^[ \t]*wix[ \t]+extension[ \t]+add[ \t]+--global[ \t]+(?<value>[^\r\n]+)') | ForEach-Object { $_.Groups['value'].Value.Trim() })
    if ($extensionLines.Count -eq 0) { throw 'No literal WiX extension installation commands were found in the CI workflow.' }
    $script:WixExtensions = @{}
    foreach ($line in $extensionLines) {
        foreach ($reference in ($line -split '\s+')) {
            if ($reference -notmatch '^(?<id>[A-Za-z0-9_.-]+\.wixext)/(?<version>\d+\.\d+\.\d+)$') {
                throw "Unsupported or unversioned WiX extension reference in the CI workflow: $reference"
            }
            $id = $Matches['id']
            $version = $Matches['version']
            if ($script:WixExtensions.ContainsKey($id) -and $script:WixExtensions[$id] -ne $version) { throw "Conflicting CI versions for WiX extension $id." }
            $script:WixExtensions[$id] = $version
        }
    }
    $requiredExtensions = @([regex]::Matches($upstream, '(?im)^[ \t]*-ext[ \t]+(?<id>[A-Za-z0-9_.-]+\.wixext)(?=[ \t\r\n]|$)') | ForEach-Object { $_.Groups['id'].Value } | Select-Object -Unique)
    if ($requiredExtensions.Count -eq 0) { throw 'No supported WiX extension references were found in build_all.ps1.' }
    foreach ($id in $requiredExtensions) {
        if (-not $script:WixExtensions.ContainsKey($id)) { throw "The CI workflow does not pin the required WiX extension $id." }
    }
    $script:RequiredWixExtensions = $requiredExtensions
    foreach ($platform in $script:BuildPlatforms) {
        if (@($presets.configurePresets | Where-Object { $_.name -ceq $platform }).Count -ne 1 -or @($presets.buildPresets | Where-Object { $_.name -ceq $platform -and $_.configurePreset -ceq $platform }).Count -ne 1) {
            throw "Missing or ambiguous configure/build preset: $platform. Review CMakePresets.json and the architecture menu."
        }
    }
    Write-Host "LLVM (CI): $script:LlvmVersion"
    Write-Host "WiX (CI): $script:WixVersion"
    Write-Host "CMake minimum: $script:CMakeMinimum"
    Write-Host "Upstream PowerShell: $script:UpstreamPowerShellVersion (temporary 5.1 adapter)"
    foreach ($id in $script:RequiredWixExtensions) { Write-Host "WiX extension: $id/$($script:WixExtensions[$id])" }
}

function Run([string] $Exe, [string[]] $Arguments = @(), [int[]] $Accepted = @(0)) {
    Write-Host "> $Exe $($Arguments -join ' ')" -ForegroundColor DarkGray
    & $Exe @Arguments | Out-Host
    $code = $LASTEXITCODE
    if ($Accepted -notcontains $code) {
        throw "$Exe failed with exit code $code (0x$('{0:X8}' -f $code))."
    }
}

# Use only the official public NuGet feed for build-tool provisioning.
# Newer .NET SDKs support --source, which also replaces source mapping.
# Older SDKs receive an explicit, standalone config without source mapping.
# WiX loads NuGet settings from its working directory instead.
function Run-NuGetProvisioning {
    param(
        [Parameter(Mandatory = $true)] [string] $Exe,
        [Parameter(Mandatory = $true)] [string[]] $Arguments,
        [switch] $UseConfigFile
    )

    if ($NoInstall) { throw 'NuGet provisioning is disabled by -NoInstall.' }
    $source = 'https://api.nuget.org/v3/index.json'
    $directory = Join-Path ([IO.Path]::GetTempPath()) ('OpenHashTab-nuget-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $directory -ErrorAction Stop | Out-Null
    try {
        $config = Join-Path $directory 'NuGet.Config'
        $content = @'
<?xml version="1.0" encoding="utf-8"?>
<configuration>
  <packageSources>
    <clear />
    <add key="nuget.org" value="https://api.nuget.org/v3/index.json" protocolVersion="3" />
  </packageSources>
  <disabledPackageSources>
    <clear />
  </disabledPackageSources>
</configuration>
'@
        # The explicit CLI config contains no mapping. The working-directory
        # config additionally clears inherited mappings for clients that load
        # settings from the normal NuGet configuration hierarchy.
        $workingContent = $content.Replace('</configuration>', "  <packageSourceMapping>`r`n    <clear />`r`n  </packageSourceMapping>`r`n</configuration>")
        $encoding = [System.Text.UTF8Encoding]::new($false)
        [IO.File]::WriteAllText($config, $workingContent, $encoding)
        Write-Host 'Using the official NuGet.org source for build-tool provisioning.'
        Push-Location -LiteralPath $directory
        try {
            if ($UseConfigFile) {
                $helpText = Capture $Exe @('tool','install','--help')
                if ($helpText -match '(?m)^\s*(?:-\w,\s*)?--source(?:\s|=|<|$)') {
                    $Arguments += @('--source', $source)
                    Write-Host 'Using the explicit .NET tool source (no inherited package source mapping).'
                } else {
                    $explicitConfig = Join-Path $directory 'ToolInstall.NuGet.Config'
                    [IO.File]::WriteAllText($explicitConfig, $content, $encoding)
                    $Arguments += @('--configfile', $explicitConfig)
                    Write-Host 'Using an isolated .NET tool configuration without package source mapping.'
                }
            }
            Run $Exe $Arguments
        } finally {
            Pop-Location
        }
    } finally {
        Remove-Item -LiteralPath $directory -Recurse -Force -ErrorAction Stop
    }
}

function Capture([string] $Exe, [string[]] $Arguments = @()) {
    $output = & $Exe @Arguments
    $code = $LASTEXITCODE
    if ($code -ne 0) { throw "$Exe failed with exit code $code." }
    return ($output -join "`n")
}

# WiX 6 returns 2 from extension list when no matching extensions exist.
# Only this read-only operation accepts an empty result with that exit code.
# Installation, compilation and validation must still succeed normally.
function Get-WixExtensions([string] $Wix) {
    Write-Host "> $Wix extension list --global" -ForegroundColor DarkGray
    $output = @(& $Wix extension list --global)
    $code = $LASTEXITCODE
    $result = $output -join "`n"
    if ($code -eq 2 -and [string]::IsNullOrWhiteSpace($result)) {
        return ''
    }
    if ($code -ne 0) {
        throw "WiX extension list failed with exit code $code. Output: $result"
    }
    return $result
}

# An unusable candidate is not a failed build; report it and try the next one.
function Probe-Version([string] $Exe) {
    try { return (Capture $Exe @('--version')) }
    catch {
        Write-Warning "Cannot run $Exe as a tool candidate: $($_.Exception.Message)"
        return ''
    }
}

function Find-Exe([string] $Name) {
    $cmd = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -ne $cmd) { return $cmd.Source }
    return $null
}

# Never persist PATH changes to the user or machine environment.
function Add-ToolPath([string] $Directory) {
    if (-not (Test-Path -LiteralPath $Directory -PathType Container)) {
        throw "Missing tool directory: $Directory"
    }
    $entries = @($env:Path -split ';' | Where-Object { $_ -and $_.TrimEnd('\') -ne $Directory.TrimEnd('\') })
    $env:Path = (@($Directory) + $entries) -join ';'
}

function Refresh-Path {
    $entries = @($env:Path -split ';') + @([Environment]::GetEnvironmentVariable('Path','Machine') -split ';') + @([Environment]::GetEnvironmentVariable('Path','User') -split ';')
    $env:Path = (($entries | Where-Object { $_ } | ForEach-Object { [Environment]::ExpandEnvironmentVariables($_) } | Select-Object -Unique) -join ';')
}

# A command alias may exist without a working App Installer registration.
# Probe the actual executable and also check the standard per-user alias path
# when the current console inherited an old PATH.
function Find-WorkingWinGet {
    $candidates = @(Get-Command 'winget.exe' -CommandType Application -All -ErrorAction SilentlyContinue | ForEach-Object { $_.Source })
    $localAppData = [Environment]::GetFolderPath('LocalApplicationData')
    if ($localAppData) {
        $aliasPath = Join-Path $localAppData 'Microsoft\WindowsApps\winget.exe'
        if (Test-Path -LiteralPath $aliasPath -PathType Leaf) { $candidates += $aliasPath }
    }
    foreach ($candidate in ($candidates | Where-Object { $_ } | Select-Object -Unique)) {
        $version = Probe-Version $candidate
        if ($version -match '(?m)^v?\d+\.\d+') { return $candidate }
    }
    return $null
}

# Register an existing/provisioned App Installer without downloading an update.
# This is a recovery probe, not a mandatory prerequisite: a clean Windows image
# may have no package to register yet.
function Register-ExistingAppInstaller {
    $command = Get-Command 'Add-AppxPackage' -ErrorAction SilentlyContinue
    if ($null -eq $command -or -not $command.Parameters.ContainsKey('RegisterByFamilyName')) { return }
    try {
        Add-AppxPackage -RegisterByFamilyName -MainPackage 'Microsoft.DesktopAppInstaller_8wekyb3d8bbwe' -ErrorAction Stop | Out-Null
    } catch {
        Write-Warning "App Installer registration did not succeed: $($_.Exception.Message)"
    }
}

# Microsoft's documented bootstrap mechanism also works on Windows Sandbox:
# https://learn.microsoft.com/windows/package-manager/winget/#install-winget-on-windows-sandbox
# Do not install PowerShell 7 or require WinGet to install itself.
function Ensure-WinGet {
    Refresh-Path
    $winget = Find-WorkingWinGet
    if ($winget) { return $winget }
    if ($NoInstall) { throw 'WinGet is unavailable; installation disabled by -NoInstall.' }

    Step 'Checking App Installer registration'
    Register-ExistingAppInstaller
    Refresh-Path
    $winget = Find-WorkingWinGet
    if ($winget) { return $winget }

    if ([Environment]::OSVersion.Version.Build -lt 17763) {
        throw 'WinGet requires Windows 10 version 1809 (build 17763) or a newer supported Windows release.'
    }
    Step 'Bootstrapping WinGet using Microsoft.WinGet.Client'
    try {
        $module = Get-Module -ListAvailable -Name 'Microsoft.WinGet.Client' | Sort-Object Version -Descending | Select-Object -First 1
        if ($null -eq $module) {
            # Older Windows PowerShell installations may lack the NuGet provider.
            # TLS 1.2 has already been enabled by the main script.
            $provider = Get-PackageProvider -Name NuGet -ListAvailable -ErrorAction SilentlyContinue | Where-Object { $_.Version -ge [version]'2.8.5.201' } | Select-Object -First 1
            if ($null -eq $provider) {
                Write-Host 'Installing NuGet package provider (current user)...'
                Install-PackageProvider -Name NuGet -MinimumVersion '2.8.5.201' -Scope CurrentUser -Force -ErrorAction Stop | Out-Null
            }
            $gallery = Get-PSRepository -Name PSGallery -ErrorAction Stop
            if ($gallery.SourceLocation.TrimEnd('/') -notin @('https://www.powershellgallery.com/api/v2','https://powershellgallery.com/api/v2')) {
                throw "PSGallery does not point to the official PowerShell Gallery: $($gallery.SourceLocation)"
            }
            Write-Host 'Installing Microsoft.WinGet.Client from PSGallery (current user)...'
            Install-Module -Name Microsoft.WinGet.Client -Repository PSGallery -Scope CurrentUser -Force -Confirm:$false -ErrorAction Stop
            $module = Get-Module -ListAvailable -Name 'Microsoft.WinGet.Client' | Sort-Object Version -Descending | Select-Object -First 1
        }
        if ($null -eq $module) { throw 'Microsoft.WinGet.Client could not be located after installation.' }
        Import-Module -Name $module.Path -ErrorAction Stop
        $repair = Get-Command 'Microsoft.WinGet.Client\Repair-WinGetPackageManager' -ErrorAction Stop
        if (-not $repair.Parameters.ContainsKey('Latest')) { throw 'The installed Microsoft.WinGet.Client module does not support -Latest. Update the module before retrying.' }
        Write-Host 'Installing or repairing the stable WinGet client for the current user...'
        # Do not use -Force: it can terminate a running WinGet client.
        & $repair -Latest -ErrorAction Stop | Out-Host
    } catch {
        throw "WinGet bootstrap failed: $($_.Exception.Message). AppX deployment, PowerShell Gallery and GitHub release downloads must be available. See https://learn.microsoft.com/windows/package-manager/winget/ for supported setup methods."
    }

    Refresh-Path
    $winget = Find-WorkingWinGet
    if (-not $winget) {
        Register-ExistingAppInstaller
        Refresh-Path
        $winget = Find-WorkingWinGet
    }
    if (-not $winget) {
        throw 'WinGet bootstrap completed but winget.exe is still unavailable or cannot run. Check the App Installer execution alias, AppX deployment logs and applicable Windows policies, then rerun the script.'
    }
    Write-Host "WinGet available: $winget" -ForegroundColor Green
    return $winget
}

function Install-Package([string] $Id, [string] $Version = '') {
    if ($NoInstall) { throw "Missing prerequisite: $Id. Installation disabled by -NoInstall." }
    $winget = Ensure-WinGet
    Step "Installing $Id"
    $arguments = @('install','--id',$Id,'--exact','--source','winget','--architecture','x64','--silent','--disable-interactivity','--accept-package-agreements','--accept-source-agreements')
    if ($Version) { $arguments += @('--version',$Version) }
    # Never force an upgrade or downgrade of a developer's existing tools.
    $arguments += '--no-upgrade'
    # PACKAGE_ALREADY_INSTALLED is acceptable only if the subsequent tool check succeeds.
    # WinGet emits UTF-8 and redraws its progress in the native console.
    # Do not route its stdout through the PowerShell object pipeline.
    $previousEncoding = [Console]::OutputEncoding
    try {
        [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
        Write-Host "> $winget $($arguments -join ' ')" -ForegroundColor DarkGray
        # The arguments above are whitespace-free switches, package IDs and versions.
        $process = Start-Process -FilePath $winget -ArgumentList $arguments -NoNewWindow -Wait -PassThru
        $code = $process.ExitCode
        if (@(0,-1978335135) -notcontains $code) {
            throw "$winget failed with exit code $code (0x$('{0:X8}' -f $code))."
        }
    } finally {
        [Console]::OutputEncoding = $previousEncoding
    }
    Refresh-Path
}

function Resolve-Tool([string] $Name, [string] $Package, [string] $PreferredDirectory) {
    if (Test-Path -LiteralPath (Join-Path $PreferredDirectory $Name) -PathType Leaf) {
        Add-ToolPath $PreferredDirectory
    }
    if (-not (Find-Exe $Name)) { Install-Package $Package }
    if (Test-Path -LiteralPath (Join-Path $PreferredDirectory $Name) -PathType Leaf) {
        Add-ToolPath $PreferredDirectory
    }
    $exe = Find-Exe $Name
    if (-not $exe) { throw "Tool is unavailable after installation: $Name" }
    Add-ToolPath (Split-Path -LiteralPath $exe)
    return $exe
}

# Preserve setup diagnostics without masking the original installer exit code.
function Write-VsInstallerDiagnostics([datetime] $Started) {
    try {
        $tempRoot = [IO.Path]::GetTempPath()
        $logs = @(Get-ChildItem -LiteralPath $tempRoot -Filter 'dd_*.log' -File -ErrorAction Stop |
            Where-Object { $_.LastWriteTime -ge $Started.AddMinutes(-1) } |
            Sort-Object -Property LastWriteTime -Descending)
        if ($logs.Count -eq 0) {
            Write-Warning "No recent Visual Studio setup logs found in $tempRoot."
            return
        }
        Write-Host 'Visual Studio setup logs from this attempt:' -ForegroundColor Yellow
        foreach ($log in $logs) { Write-Host "  $($log.FullName)" }
        $archive = Join-Path $tempRoot ('OpenHashTab-VSSetup-' + [guid]::NewGuid().ToString('N') + '.zip')
        Compress-Archive -LiteralPath @($logs | ForEach-Object { $_.FullName }) -DestinationPath $archive -ErrorAction Stop
        Write-Host "Diagnostic archive: $archive" -ForegroundColor Yellow
        Write-Host 'Review the archive for personal information before sharing it.'
    } catch {
        Write-Warning "Unable to collect setup logs automatically: $($_.Exception.Message)"
    }
}

function Run-VsInstaller([string] $Exe, [string[]] $Arguments) {
    if ($NoInstall -or $NoVisualStudioChanges) { throw 'Visual Studio installation or modification is disabled.' }
    $principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Visual Studio setup requires elevation. Rerun this script from an administrator console, or install the listed components manually.'
    }
    Write-Host "> $Exe $($Arguments -join ' ')" -ForegroundColor DarkGray
    $started = Get-Date
    $process = Start-Process -FilePath $Exe -ArgumentList $Arguments -WorkingDirectory ([IO.Path]::GetTempPath()) -Wait -PassThru
    if ($process.ExitCode -ne 0) { Write-VsInstallerDiagnostics $started }
    if ($process.ExitCode -in @(1641,3010)) {
        throw 'Visual Studio requires a restart. Restart Windows and rerun this script.'
    }
    if ($process.ExitCode -eq 8006) {
        throw 'Visual Studio Installer detected blocking processes (8006). Close related applications or restart Windows if the processes remain. No process was forcibly terminated.'
    }
    if ($process.ExitCode -eq 1603) {
        throw 'Visual Studio Installer failed (1603). This is a generic setup failure; inspect the setup logs listed above to identify its cause. No automatic retry or repair was attempted.'
    }
    if ($process.ExitCode -ne 0) { throw "Visual Studio Installer failed: $($process.ExitCode). Check the setup logs listed above or in TEMP." }
}

function Get-VisualStudioRoots([switch] $IncludePrerelease, [switch] $IncludeIncomplete) {
    if (-not (Test-Path -LiteralPath $script:VsWhere -PathType Leaf)) { return }
    $arguments = @('-products','*','-version','[17.0,)','-format','json')
    if ($IncludePrerelease) { $arguments += '-prerelease' }
    if ($IncludeIncomplete) { $arguments += '-all' }
    $json = Capture $script:VsWhere $arguments
    $instances = ConvertFrom-Json -InputObject $json
    foreach ($instance in $instances) {
        if ($null -ne $instance -and $instance.installationPath -and (Test-Path -LiteralPath $instance.installationPath -PathType Container)) {
            [string]$instance.installationPath
        }
    }
}

function Get-ToolsetInventory([string] $Root) {
    $toolsetRoot = Join-Path $Root 'VC\Tools\MSVC'
    $toolsets = @()
    if (Test-Path -LiteralPath $toolsetRoot -PathType Container) {
        $toolsets = @(Get-ChildItem -LiteralPath $toolsetRoot -Directory -ErrorAction Stop | Where-Object { $_.Name -match '^\d+(\.\d+)+$' })
    }
    if ($toolsets.Count -eq 0) {
        $required = @(Get-RequiredVcComponents)
        [pscustomobject]@{ Root = $Root; Toolset = ''; Version = [version]'0.0'; Missing = $required; Score = $required.Count }
        return
    }
    foreach ($toolset in $toolsets) {
        $missing = @()
        foreach ($platform in $script:BuildPlatforms) {
            $arch = $platform.ToLowerInvariant()
            $vcId = if ($arch -eq 'arm64') { 'Microsoft.VisualStudio.Component.VC.Tools.ARM64' } else { 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64' }
            $atlId = if ($arch -eq 'arm64') { 'Microsoft.VisualStudio.Component.VC.ATL.ARM64' } else { 'Microsoft.VisualStudio.Component.VC.ATL' }
            if (-not (Test-Path -LiteralPath (Join-Path $toolset.FullName 'include\vcruntime.h') -PathType Leaf)) { $missing += $vcId }
            foreach ($lib in @('msvcrtd.lib','oldnames.lib','libcmt.lib','libcmtd.lib','msvcprt.lib','libcpmt.lib')) {
                if (-not (Test-Path -LiteralPath (Join-Path $toolset.FullName "lib\$arch\$lib") -PathType Leaf)) { $missing += $vcId; break }
            }
            if (-not (Test-Path -LiteralPath (Join-Path $toolset.FullName "atlmfc\lib\$arch\atls.lib") -PathType Leaf) -or -not (Test-Path -LiteralPath (Join-Path $toolset.FullName 'atlmfc\include\atlbase.h') -PathType Leaf)) { $missing += $atlId }
        }
        $missing = @($missing | Select-Object -Unique)
        [pscustomobject]@{ Root = $Root; Toolset = $toolset.FullName; Version = [version]$toolset.Name; Missing = $missing; Score = $missing.Count }
    }
}

function Get-BestToolset([string[]] $Roots) {
    $inventory = @(foreach ($root in $Roots) { Get-ToolsetInventory $root })
    $inventory | Sort-Object -Property @{Expression={$_.Score};Descending=$false},@{Expression={$_.Version};Descending=$true} | Select-Object -First 1
}

function Get-CompleteSdk {
    $root = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
    $registry = Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -Name KitsRoot10 -ErrorAction SilentlyContinue
    if ($null -ne $registry -and $registry.PSObject.Properties['KitsRoot10'] -and $registry.KitsRoot10) { $root = $registry.KitsRoot10 }
    $versions = @(Get-ChildItem -Path (Join-Path $root 'Lib\*') -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^\d+(\.\d+)+$' } | Sort-Object -Property @{Expression={[version]$_.Name};Descending=$true})
    foreach ($version in $versions) {
        $complete = $true
        foreach ($platform in $script:BuildPlatforms) {
            $arch = $platform.ToLowerInvariant()
            foreach ($relative in @("um\$arch\kernel32.lib","um\$arch\user32.lib","ucrt\$arch\ucrt.lib","ucrt\$arch\ucrtd.lib")) {
                if (-not (Test-Path -LiteralPath (Join-Path $version.FullName $relative) -PathType Leaf)) { $complete = $false }
            }
        }
        foreach ($relative in @('um\Windows.h','ucrt\stdio.h','shared\sdkddkver.h')) {
            if (-not (Test-Path -LiteralPath (Join-Path $root "Include\$($version.Name)\$relative") -PathType Leaf)) { $complete = $false }
        }
        if ($complete) { return [pscustomobject]@{ Root=$root; Version=$version.Name } }
    }
}

# Only called when no installed SDK satisfies the selected architectures.
# Use the selected VS instance's local catalog, not another instance's channel.
function Resolve-SdkComponent([string] $Root) {
    $instances = Capture $script:VsWhere @('-all','-products','*','-prerelease','-format','json') | ConvertFrom-Json
    $matching = @($instances | Where-Object { $_.installationPath.TrimEnd('\') -eq $Root.TrimEnd('\') })
    if ($matching.Count -ne 1 -or $matching[0].instanceId -notmatch '^[A-Za-z0-9_-]+$') {
        throw "Cannot locate the selected Visual Studio instance catalog: $Root"
    }
    $catalog = Join-Path $env:ProgramData "Microsoft\VisualStudio\Packages\_Instances\$($matching[0].instanceId)\catalog.json"
    if (-not (Test-Path -LiteralPath $catalog -PathType Leaf)) { throw "Visual Studio SDK component catalog not found: $catalog. Install a complete Windows SDK using Visual Studio Installer." }
    $manifest = Get-Content -LiteralPath $catalog -Raw | ConvertFrom-Json
    $choices = @(foreach ($package in $manifest.packages) {
        if ($package.id -match '^Microsoft\.VisualStudio\.Component\.Windows(?:10|11)SDK\.(?<build>\d+)$') {
            [pscustomobject]@{ Id = [string]$package.id; Build = [int]$Matches['build'] }
        }
    })
    if ($choices.Count -eq 0) { throw "No versioned Windows SDK components were found in $catalog. Install a complete SDK manually." }
    $selected = $choices | Sort-Object -Property @{Expression={$_.Build};Descending=$true},Id | Select-Object -First 1
    Write-Host "SDK component resolved from the selected Visual Studio catalog: $($selected.Id)"
    return $selected.Id
}

# Choose once. Never switch instances after modifying an installation.
function Get-ExistingVisualStudio {
    # The installer registration state is not a test of a native toolchain.
    # -all also returns instances left incomplete by a cancelled modification.
    $stable = @(Get-VisualStudioRoots -IncludeIncomplete)
    $all = @(Get-VisualStudioRoots -IncludePrerelease -IncludeIncomplete)
    $normal = @(Get-VisualStudioRoots -IncludePrerelease)
    if ($all.Count -eq 0) {
        if ($VisualStudioPath) { throw "Requested Visual Studio instance was not found: $VisualStudioPath" }
        return
    }

    $candidates = @(foreach ($root in $all) {
        $toolset = Get-BestToolset @($root)
        $isStable = $stable -contains $root
        $isNormal = $normal -contains $root
        $channel = if ($isStable) { 'stable' } else { 'prerelease' }
        $state = if ($isNormal) { 'normal' } else { 'reported only by vswhere -all' }
        $toolsetPath = if ($toolset.Toolset) { $toolset.Toolset } else { '<not found>' }
        Write-Host "Instance: $root ($channel; $state)"
        Write-Host "  MSVC: $toolsetPath"
        if ($toolset.Score -eq 0) {
            Write-Host '  Required MSVC/ATL files found.' -ForegroundColor Green
        } else {
            Write-Host "  Missing components: $($toolset.Missing -join ', ')" -ForegroundColor Yellow
        }
        [pscustomobject]@{
            Root = $root; Stable = $isStable; Normal = $isNormal
            Score = $toolset.Score; Version = $toolset.Version
        }
    })

    if ($VisualStudioPath) {
        $requested = [IO.Path]::GetFullPath($VisualStudioPath).TrimEnd('\')
        $match = @($candidates | Where-Object { $_.Root.TrimEnd('\') -eq $requested })
        if ($match.Count -ne 1) { throw "Requested Visual Studio instance is not registered: $requested" }
        return $match[0].Root
    }

    # Prefer an already complete toolchain over modifying any installation.
    # Stable wins ties; a usable prerelease can be reused without modifying it.
    $complete = @($candidates | Where-Object { $_.Score -eq 0 })
    if ($complete.Count -gt 0) {
        $best = $complete | Sort-Object -Property @{Expression={$_.Stable};Descending=$true},@{Expression={$_.Normal};Descending=$true},@{Expression={$_.Version};Descending=$true},Root | Select-Object -First 1
        return $best.Root
    }
    $eligible = @($candidates | Where-Object { $_.Stable -or $AllowPrerelease })
    if ($eligible.Count -eq 0) {
        throw 'No existing toolchain has all required files. Specify -VisualStudioPath or -AllowPrerelease to authorize modifying a prerelease instance.'
    }
    $best = $eligible | Sort-Object -Property @{Expression={$_.Stable};Descending=$true},@{Expression={$_.Score};Descending=$false},@{Expression={$_.Normal};Descending=$true},@{Expression={$_.Version};Descending=$true},Root | Select-Object -First 1
    return $best.Root
}

function Ensure-ArchitectureDependencies([string] $Root) {
    Step "Checking physical MSVC, ATL and Windows SDK libraries for $($script:BuildPlatforms -join ', ')"
    $requestedComponents = @()
    while ($true) {
        $best = Get-BestToolset @($Root)
        if ($null -eq $best) { throw "No MSVC inventory available for $Root" }
        $sdk = Get-CompleteSdk
        $missing = @($best.Missing)
        if ($null -eq $sdk) {
            if ($NoInstall -or $NoVisualStudioChanges) { throw "No complete Windows SDK found for $($script:BuildPlatforms -join ', '); installation is disabled." }
            $missing += (Resolve-SdkComponent $Root)
        }
        Write-Host "Selected instance: $Root"
        Write-Host "Selected toolset: $($best.Toolset)"
        if ($missing.Count -eq 0) { break }
        # If a component was requested already but its files are still absent,
        # stop rather than repeatedly modifying the same installation.
        $newMissing = @($missing | Where-Object { $requestedComponents -notcontains $_ })
        if ($newMissing.Count -eq 0) { throw "Required libraries are still missing in $Root after installation: $($missing -join ', '). Check this instance in Visual Studio Installer." }
        Write-Host 'Missing components (only these will be requested):' -ForegroundColor Yellow
        foreach ($component in $newMissing) { Write-Host "  $component" }
        if ($NoInstall -or $NoVisualStudioChanges) { throw "Visual Studio changes disabled; missing components in ${Root}: $($missing -join ', ')" }
        if (-not $VisualStudioPath -and -not $AllowPrerelease -and @(Get-VisualStudioRoots -IncludeIncomplete) -notcontains $Root) {
            throw 'The selected prerelease toolchain requires changes. Specify -VisualStudioPath or -AllowPrerelease to authorize them.'
        }
        if (@(Get-VisualStudioRoots -IncludePrerelease) -notcontains $Root) {
            Write-Warning 'This instance is not returned by the normal vswhere query. Its setup state may be incomplete. The installer will check whether modification is possible.'
        }
        $setup = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\setup.exe'
        if (-not (Test-Path -LiteralPath $setup -PathType Leaf)) { throw "Visual Studio Installer not found: $setup" }
        $arguments = @('modify','--installPath',('"' + $Root + '"'),'--passive','--norestart')
        foreach ($component in $newMissing) { $arguments += @('--add',$component) }
        Run-VsInstaller $setup $arguments
        $requestedComponents += $newMissing
    }
    Write-Host "MSVC toolset: $($best.Toolset)" -ForegroundColor Green
    Write-Host "Windows SDK: $($sdk.Root) ($($sdk.Version))" -ForegroundColor Green
    $env:OPENHASHTAB_VCTOOLS = $best.Toolset
    $env:OPENHASHTAB_SDKROOT = $sdk.Root
    $env:OPENHASHTAB_SDKVERSION = $sdk.Version
    $sdkInclude = Join-Path $sdk.Root "Include\$($sdk.Version)"
    $env:INCLUDE = (@((Join-Path $best.Toolset 'include'), (Join-Path $best.Toolset 'atlmfc\include')) + @(foreach ($dir in @('ucrt','shared','um','winrt','cppwinrt')) { $candidate = Join-Path $sdkInclude $dir; if (Test-Path -LiteralPath $candidate -PathType Container) { $candidate } })) -join ';'
    return $Root
}

function Ensure-VisualStudio {
    Step 'Checking existing Visual Studio installations'
    $script:VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $existing = Get-ExistingVisualStudio
    if ($existing) {
        Write-Host "Selected Visual Studio instance: $existing"
        return $existing
    }
    # Never install a second instance when a registered instance needs attention.
    if (Test-Path -LiteralPath $script:VsWhere -PathType Leaf) {
        $registered = Capture $script:VsWhere @('-all','-products','*','-prerelease','-format','json')
        if (@($registered | ConvertFrom-Json | Where-Object { $_ }).Count -gt 0) {
            throw 'Visual Studio is registered but no usable VS 2022 or newer instance was found. Check Visual Studio Installer; no changes were made.'
        }
    }
    if ($NoInstall -or $NoVisualStudioChanges) { throw 'No Visual Studio instance found; installation is disabled.' }
    $components = @(Get-RequiredVcComponents) + @(
        'Microsoft.VisualStudio.Component.VC.CMake.Project'
    )
    $add = @()
    foreach ($component in $components) { $add += @('--add', $component) }
    $bootstrapper = Join-Path $env:TEMP ('vs_buildtools_' + [guid]::NewGuid().ToString('N') + '.exe')
    try {
        $url = 'https://aka.ms/vs/stable/vs_buildtools.exe'
        Invoke-WebRequest -Uri $url -OutFile $bootstrapper -UseBasicParsing
        $signature = Get-AuthenticodeSignature -LiteralPath $bootstrapper
        $signer = if ($null -ne $signature.SignerCertificate) { $signature.SignerCertificate.Subject } else { '<none>' }
        if ($signature.Status -ne 'Valid' -or $signer -notmatch '(^|,\s*)O=Microsoft Corporation(,|$)') {
            throw "Visual Studio bootstrapper signature verification failed. URL: $url; Status: $($signature.Status); Detail: $($signature.StatusMessage); Signer: $signer"
        }
        Run-VsInstaller $bootstrapper (@('--passive','--wait','--norestart','--add','Microsoft.VisualStudio.Workload.VCTools') + $add)
    } finally {
        if (Test-Path -LiteralPath $bootstrapper) { Remove-Item -LiteralPath $bootstrapper -Force }
    }
    $path = Get-ExistingVisualStudio
    if (-not $path) { throw 'Visual Studio Build Tools were not detected after installation.' }
    return $path
}

# Convert the upstream script without modifying the repository.
function Invoke-UpstreamBuildPS51([string] $RepositoryPath) {
    $upstream = Join-Path $RepositoryPath 'build_all.ps1'
    $source = Get-Content -LiteralPath $upstream -Raw
    $tokens = $null
    $parseErrors = $null
    $ast = [System.Management.Automation.Language.Parser]::ParseInput(
        $source, [ref]$tokens, [ref]$parseErrors)
    if ($parseErrors.Count -ne 0) {
        throw "The upstream build script cannot be parsed by PowerShell 5.1: $($parseErrors[0].Message)"
    }

    # Fail closed if upstream introduces commands that have not been reviewed.
    $knownCommands = @('Resolve-Path', 'Push-Location', 'Pop-Location', 'Add-Signature', 'cmake', 'wix')
    $commands = $ast.FindAll({ param($node) $node -is [System.Management.Automation.Language.CommandAst] }, $true)
    foreach ($command in $commands) {
        $name = $command.GetCommandName()
        if ($knownCommands -contains $name) { continue }
        if ($command.Extent.Text -ceq '& $Env:AUTHENTICODE_SIGN $File.Path') { continue }
        throw "Unrecognized upstream command; compatibility adapter requires review: $($command.Extent.Text)"
    }

    $nativeWrapper = @'
# Windows PowerShell 5.1 does not stop automatically on a native exit code.
function Invoke-CheckedNative {
    $executable = [string]$args[0]
    $nativeArguments = @($args | Select-Object -Skip 1)
    # Pin the selected MSVC and SDK for every architecture, including existing caches.
    if ($executable -eq 'cmake' -and $nativeArguments.Count -eq 2 -and $nativeArguments[0] -eq '--preset') {
        $platform = $nativeArguments[1]
        $vc = $env:OPENHASHTAB_VCTOOLS.Replace('\','/')
        $sdk = $env:OPENHASHTAB_SDKROOT.Replace('\','/')
        $version = $env:OPENHASHTAB_SDKVERSION
        $compileFlags = '/vctoolsdir "' + $vc + '" /winsdkdir "' + $sdk + '" /winsdkversion ' + $version
        $linkFlags = '/vctoolsdir:"' + $vc + '" /winsdkdir:"' + $sdk + '" /winsdkversion:' + $version
        $cache = Join-Path ([IO.Path]::GetTempPath()) ('OpenHashTab-cache-' + [guid]::NewGuid().ToString('N') + '.cmake')
        try {
            # Keep CMake's existing/default flags and replace only our own previous suffix.
            # CMake loads the existing cache before processing -C.
            $lines = @(
                'function(oht_append_flags name extra)'
                '  set(marker "OHT_EXTRA_${name}")'
                '  if(DEFINED CACHE{${name}})'
                '    set(base "$CACHE{${name}}")'
                '    if(DEFINED CACHE{${marker}})'
                '      string(REPLACE "$CACHE{${marker}}" "" base "${base}")'
                '    else()'
                '      # Remove flags produced by the previous compatibility script, if present.'
                '      string(REGEX REPLACE [=[/vctoolsdir(:| )[ ]*"[^"]*"[ ]*/winsdkdir(:| )[ ]*"[^"]*"[ ]*/winsdkversion(:| )[ ]*[0-9.]+]=] "" base "${base}")'
                '    endif()'
                '    string(STRIP "${base}" base)'
                '    string(STRIP "${base} ${extra}" base)'
                '    set(${name} "${base}" CACHE STRING "Compiler or linker flags" FORCE)'
                '  else()'
                '    set(${name}_INIT "${${name}_INIT} ${extra}" CACHE STRING "Initial compiler or linker flags" FORCE)'
                '  endif()'
                '  set(${marker} "${extra}" CACHE INTERNAL "OpenHashTab adapter flags" FORCE)'
                'endfunction()'
            )
            foreach ($name in @('CMAKE_C_FLAGS','CMAKE_CXX_FLAGS','CMAKE_ASM_FLAGS')) { $lines += "oht_append_flags($name [==[$compileFlags]==])" }
            foreach ($name in @('CMAKE_EXE_LINKER_FLAGS','CMAKE_SHARED_LINKER_FLAGS','CMAKE_MODULE_LINKER_FLAGS')) { $lines += "oht_append_flags($name [==[$linkFlags]==])" }
            [IO.File]::WriteAllLines($cache, [string[]]$lines, [Text.UTF8Encoding]::new($false))
            Write-Host "Configuring $platform with Windows SDK $version and MSVC $vc"
            & $executable @nativeArguments -C $cache
            $nativeExitCode = $LASTEXITCODE
        } finally { Remove-Item -LiteralPath $cache -Force }
    } else {
        & $executable @nativeArguments
        $nativeExitCode = $LASTEXITCODE
    }
    if ($nativeExitCode -ne 0) {
        throw "Native command failed: $executable (exit code $nativeExitCode)"
    }
}
'@

    # Require exactly the expected upstream constructs before adapting them.
    $versionPattern = '(?im)^[ \t]*#Requires[ \t]+-Version[ \t]+' + [regex]::Escape($script:UpstreamPowerShellVersion) + '[ \t]*(?=\r?$)'
    $preferencePattern = '(?m)^[ \t]*\$PSNativeCommandUseErrorActionPreference[ \t]*=[ \t]*\$true[ \t]*(?=\r?$)'
    $rootPattern = '(?m)^[ \t]*Push-Location[ \t]+\$PSScriptRoot[ \t]*(?=\r?$)'
    $cmakePattern = '(?m)^([ \t]*)cmake(?=[ \t])'
    $wixPattern = '(?m)^([ \t]*)wix(?=[ \t])'
    $signPattern = '(?m)^([ \t]*)&[ \t]+\$Env:AUTHENTICODE_SIGN(?=[ \t])'
    $platformPattern = '(?m)^[ \t]*\$Platforms[ \t]*=[ \t]*"x86"[ \t]*,[ \t]*"x64"[ \t]*,[ \t]*"ARM64"[ \t]*(?=\r?$)'
    $checks = @(
        @{ Pattern = $platformPattern; Count = 1; Name = 'platform declaration' }
        @{ Pattern = $versionPattern; Count = 1; Name = 'PowerShell version requirement' }
        @{ Pattern = $preferencePattern; Count = 1; Name = 'native error preference' }
        @{ Pattern = $rootPattern; Count = 1; Name = 'repository location' }
        @{ Pattern = $cmakePattern; Count = 2; Name = 'CMake commands' }
        @{ Pattern = $wixPattern; Count = 2; Name = 'WiX commands' }
        @{ Pattern = $signPattern; Count = 1; Name = 'signing command' }
    )
    foreach ($check in $checks) {
        if ([regex]::Matches($source, $check.Pattern).Count -ne $check.Count) {
            throw "Unexpected upstream script structure: $($check.Name). No build was started."
        }
    }
    $buildLiteral = ($script:BuildPlatforms | ForEach-Object { "'$_'" }) -join ', '
    $installerLiteral = ($script:InstallerPlatforms | ForEach-Object { "'$_'" }) -join ', '
    $platformDeclaration = '$Platforms = @(' + $buildLiteral + ')' + "`r`n" + '$InstallerPlatforms = @(' + $installerLiteral + ')'
    $source = [regex]::Replace($source, $platformPattern, $platformDeclaration.Replace('$', '$$'))
    $source = [regex]::Replace($source, $versionPattern, '#Requires -Version 5.1')
    $source = [regex]::Replace($source, $preferencePattern, $nativeWrapper.Replace('$', '$$'))
    # The temporary file lives outside the repository. Preserve the original working directory.
    $rootLiteral = "'" + $RepositoryPath.Replace("'", "''") + "'"
    $source = [regex]::Replace($source, $rootPattern, (("Push-Location -LiteralPath $rootLiteral").Replace('$', '$$')))
    $source = [regex]::Replace($source, $cmakePattern, '$1Invoke-CheckedNative cmake')
    $source = [regex]::Replace($source, $wixPattern, '$1Invoke-CheckedNative wix')
    foreach ($extension in $script:RequiredWixExtensions) {
        $pattern = '(?im)(^[ \t]*-ext[ \t]+)' + [regex]::Escape($extension) + '(?=[ \t\r\n]|$)'
        $reference = "$extension/$($script:WixExtensions[$extension])"
        if ([regex]::Matches($source, $pattern).Count -lt 1) { throw "Missing WiX extension reference in the temporary build: $extension" }
        $source = [regex]::Replace($source, $pattern, ('${1}' + $reference))
    }
    $source = [regex]::Replace($source, $signPattern, '$1Invoke-CheckedNative $$Env:AUTHENTICODE_SIGN')
    $loopPattern = '(?m)^([ \t]*)foreach \(\$Platform in \$Platforms\) \{[ \t]*(?=\r?$)'
    $loops = [regex]::Matches($source, $loopPattern)
    if ($loops.Count -ne 2) { throw 'Unexpected platform loop structure in upstream script.' }
    # The second loop packages only the selected MSI targets.
    $packagingLoop = $loops[1]
    $source = $source.Remove($packagingLoop.Index, $packagingLoop.Length).Insert($packagingLoop.Index, $packagingLoop.Value.Replace('$Platforms', '$InstallerPlatforms'))
    $loop = [regex]::Match($source, $loopPattern)
    $preflight = '    # Verify all target toolchains before starting the first build.' + "`r`n" + '    foreach ($PreflightPlatform in $Platforms) {' + "`r`n" + '        Invoke-CheckedNative cmake --preset $PreflightPlatform' + "`r`n" + '    }' + "`r`n"
    $source = $source.Insert($loop.Index, $preflight)

    # Parse the adapted script again before writing or executing it.
    $tokens = $null
    $parseErrors = $null
    $null = [System.Management.Automation.Language.Parser]::ParseInput(
        $source, [ref]$tokens, [ref]$parseErrors)
    if ($parseErrors.Count -ne 0) {
        throw "Adapted script has syntax errors: $($parseErrors[0].Message)"
    }

    $tempScript = Join-Path ([IO.Path]::GetTempPath()) ('OpenHashTab-build-' + [guid]::NewGuid().ToString('N') + '.ps1')
    try {
        Set-Content -LiteralPath $tempScript -Value $source -Encoding UTF8
        Write-Host "Temporary compatibility script: $tempScript"
        $windowsPowerShell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
        Run $windowsPowerShell @('-NoProfile','-NonInteractive','-ExecutionPolicy','Bypass','-File',$tempScript)
    } finally {
        if (Test-Path -LiteralPath $tempScript -PathType Leaf) {
            Remove-Item -LiteralPath $tempScript -Force
        }
    }
}

try {
    $script:InstallerPlatforms = @(Select-BuildPlatforms)
    if ($script:InstallerPlatforms.Count -eq 0) {
        $skipPause = $true
        $exitCode = 0
        Write-Host 'No build requested.'
        exit 0
    }
    $script:BuildPlatforms = @(Get-RequiredBuildPlatforms $script:InstallerPlatforms)
    Step 'Checking prerequisites'
    if ($PSVersionTable.PSVersion -lt [version]'5.1') { throw 'PowerShell 5.1 or later is required.' }
    if (-not [Environment]::Is64BitProcess -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { throw 'Run this script in 64-bit PowerShell on x64 Windows.' }
    $repo = [IO.Path]::GetFullPath($PSScriptRoot)
    if ($repo -match '\s') { throw "The current upstream NASM rules require a repository path without whitespace: $repo" }
    foreach ($relative in @('build_all.ps1','CMakeLists.txt','CMakePresets.json','Setup\Package.wxs')) {
        if (-not (Test-Path -LiteralPath (Join-Path $repo $relative) -PathType Leaf)) {
            throw "Missing repository file: $relative. Place this script in the OpenHashTab repository root."
        }
    }
    Read-RepositoryRequirements $repo
    Write-Host "Repository: $repo"
    Write-Host "Compilation targets: $($script:BuildPlatforms -join ', ')" -ForegroundColor Green
    Write-Host "Installer targets: $($script:InstallerPlatforms -join ', ')" -ForegroundColor Green
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

    $git = Resolve-Tool 'git.exe' 'Git.Git' "$env:ProgramFiles\Git\cmd"
    Run $git @('--version')
    $vs = Ensure-VisualStudio
    $vs = Ensure-ArchitectureDependencies $vs
    Write-Host "Visual Studio: $vs"

    Step "Checking LLVM $script:LlvmVersion"
    $llvmDir = $null
    $standardLlvm = Join-Path $env:ProgramFiles 'LLVM\bin'
    $pathClang = Find-Exe 'clang-cl.exe'
    $llvmCandidates = @($standardLlvm)
    if ($pathClang) { $llvmCandidates += (Split-Path -LiteralPath $pathClang) }
    foreach ($candidate in ($llvmCandidates | Select-Object -Unique)) {
        $clang = Join-Path $candidate 'clang-cl.exe'
        $lld = Join-Path $candidate 'lld-link.exe'
        if ((Test-Path -LiteralPath $clang -PathType Leaf) -and (Test-Path -LiteralPath $lld -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $candidate 'llvm-rc.exe') -PathType Leaf)) {
            if ((Probe-Version $clang) -match $script:LlvmVersionPattern -and (Probe-Version $lld) -match $script:LldVersionPattern) { $llvmDir = $candidate; break }
        }
    }
    if (-not $llvmDir) {
        Install-Package 'LLVM.LLVM' $script:LlvmVersion
        $llvmDir = $standardLlvm
    }
    Add-ToolPath $llvmDir
    foreach ($name in @('clang-cl.exe','lld-link.exe','llvm-rc.exe')) {
        if (-not (Test-Path -LiteralPath (Join-Path $llvmDir $name) -PathType Leaf)) { throw "Missing LLVM executable: $name in $llvmDir" }
    }
    $clangVersion = Capture (Join-Path $llvmDir 'clang-cl.exe') @('--version')
    $lldVersion = Capture (Join-Path $llvmDir 'lld-link.exe') @('--version')
    if ($clangVersion -notmatch $script:LlvmVersionPattern -or $lldVersion -notmatch $script:LldVersionPattern) { throw "LLVM $script:LlvmVersion is required by the local CI pin. Install that version side-by-side or make it available on PATH; existing installations are not forcibly replaced." }
    Write-Host $clangVersion
    Write-Host $lldVersion

    $nasm = Resolve-Tool 'nasm.exe' 'NASM.NASM' "$env:ProgramFiles\NASM"
    Run $nasm @('--version')
    $cmakeCandidates = @()
    $ninjaDirectories = @()
    foreach ($root in (@($vs) + @(Get-VisualStudioRoots -IncludePrerelease -IncludeIncomplete) | Select-Object -Unique)) {
        $candidate = Join-Path $root 'Common7\IDE\CommonExtensions\Microsoft\CMake'
        $cmakeCandidates += (Join-Path $candidate 'CMake\bin\cmake.exe')
        $ninjaDirectories += (Join-Path $candidate 'Ninja')
    }
    $cmakeCandidates += @((Find-Exe 'cmake.exe'), (Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe'))
    $cmake = $null
    foreach ($candidate in ($cmakeCandidates | Where-Object { $_ } | Select-Object -Unique)) {
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            $versionText = Probe-Version $candidate
            if ($versionText -match 'cmake version (\d+\.\d+\.\d+)' -and [version]$Matches[1] -ge $script:CMakeMinimum) { $cmake = $candidate; break }
        }
    }
    if (-not $cmake) {
        Install-Package 'Kitware.CMake'
        $cmake = Resolve-Tool 'cmake.exe' 'Kitware.CMake' (Join-Path $env:ProgramFiles 'CMake\bin')
    }
    Add-ToolPath (Split-Path -LiteralPath $cmake)
    foreach ($dir in $ninjaDirectories) {
        if (Test-Path -LiteralPath (Join-Path $dir 'ninja.exe') -PathType Leaf) { Add-ToolPath $dir; break }
    }
    $ninja = Resolve-Tool 'ninja.exe' 'Ninja-build.Ninja' (Join-Path $env:ProgramFiles 'Ninja')
    Write-Host "CMake executable: $cmake"
    Write-Host "Ninja executable: $ninja"
    $cmakeVersion = Capture $cmake @('--version')
    if ($cmakeVersion -notmatch 'cmake version (\d+\.\d+\.\d+)') { throw 'Cannot determine CMake version.' }
    if ([version]$Matches[1] -lt $script:CMakeMinimum) { throw "CMake $script:CMakeMinimum or newer is required." }
    Write-Host $cmakeVersion
    Run $ninja @('--version')

    Step 'Checking .NET SDK and WiX'
    # Reuse an existing compatible WiX before installing a private copy.
    $wix = $null
    $globalWix = Join-Path $env:USERPROFILE '.dotnet\tools\wix.exe'
    $wixDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) "OpenHashTab\build-tools\wix-$script:WixVersion"
    $privateWix = Join-Path $wixDir 'wix.exe'
    $candidates = @((Find-Exe 'wix.exe'), $globalWix, $privateWix)
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            if ((Probe-Version $candidate) -match $script:WixVersionPattern) {
                $wix = $candidate
                break
            }
        }
    }
    if (-not $wix) {
        if ($NoInstall) { throw "WiX $script:WixVersion is unavailable; installation disabled by -NoInstall." }
        $dotnet = Resolve-Tool 'dotnet.exe' 'Microsoft.DotNet.SDK.10' "$env:ProgramFiles\dotnet"
        $sdks = Capture $dotnet @('--list-sdks')
        $runtimes = Capture $dotnet @('--list-runtimes')
        $hasSdk6To8 = $sdks -match '(?m)^[6-8]\.'
        $hasSdk9Plus = $sdks -match '(?m)^(9|[1-9][0-9]+)\.'
        $hasRuntime6 = $runtimes -match '(?m)^Microsoft\.NETCore\.App 6\.'
        if (-not $hasSdk9Plus -and -not ($hasSdk6To8 -and $hasRuntime6)) {
            Install-Package 'Microsoft.DotNet.SDK.10'
            $sdks = Capture $dotnet @('--list-sdks')
            $hasSdk9Plus = $sdks -match '(?m)^(9|[1-9][0-9]+)\.'
            if (-not $hasSdk9Plus) { throw 'Install .NET SDK 9 or newer to provision WiX with runtime roll-forward.' }
        }
        New-Item -ItemType Directory -Path $wixDir -Force | Out-Null
        $wix = $privateWix
        if (Test-Path -LiteralPath $wix -PathType Leaf) {
            throw "A private WiX installation exists but could not be used: $wix. Repair or remove that private installation before retrying."
        } else {
            $arguments = @('tool','install','wix','--tool-path',$wixDir,'--version',$script:WixVersion)
            if ($hasSdk9Plus) { $arguments += '--allow-roll-forward' }
            Run-NuGetProvisioning -Exe $dotnet -Arguments $arguments -UseConfigFile
        }
    }
    Add-ToolPath (Split-Path -LiteralPath $wix)
    $wixVersion = Capture $wix @('--version')
    if ($wixVersion -notmatch $script:WixVersionPattern) { throw "Unexpected WiX version: $wixVersion" }
    $extensions = Get-WixExtensions $wix
    foreach ($extension in $script:RequiredWixExtensions) {
        $extensionVersion = $script:WixExtensions[$extension]
        $reference = "$extension/$extensionVersion"
        # Match a complete, healthy extension entry; do not accept '(damaged)'.
        $pattern = '(?im)^[ \t]*' + [regex]::Escape($extension) + '[ \t]+' + [regex]::Escape($extensionVersion) + '[ \t]*\r?$'
        if ($extensions -notmatch $pattern) {
            if ($NoInstall) { throw "Missing WiX extension: $reference. Installation disabled by -NoInstall." }
            Run-NuGetProvisioning -Exe $wix -Arguments @('extension','add','--global',$reference)
            $extensions = Get-WixExtensions $wix
            if ($extensions -notmatch $pattern) { throw "WiX extension was not detected after installation: $reference" }
        }
    }
    Run $wix @('extension','list','--global')

    Step 'Building current repository checkout'
    Push-Location -LiteralPath $repo
    try {
        if (Test-Path -LiteralPath '.git') {
            Run $git @('log','-1','--oneline')
            Run $git @('status','--short','--untracked-files=no')
        }
        Step "Building $($script:BuildPlatforms -join ", ") using a temporary PowerShell 5.1 adaptation"
        Invoke-UpstreamBuildPS51 $repo
        Step 'Checking installers'
        foreach ($platform in $script:InstallerPlatforms) {
            foreach ($scope in @('User','Machine')) {
                $msi = Join-Path $repo "build\installer\OpenHashTab_${scope}_${platform}.msi"
                if (-not (Test-Path -LiteralPath $msi -PathType Leaf)) { throw "Missing installer: $msi" }
                $hash = (Get-FileHash -LiteralPath $msi -Algorithm SHA256).Hash
                $length = (Get-Item -LiteralPath $msi).Length
                Write-Host "$msi ($length bytes)" -ForegroundColor Green
                Write-Host "  SHA256: $hash"
            }
        }
    } finally { Pop-Location }
    $exitCode = 0
    Write-Host "`nBuild completed successfully." -ForegroundColor Green
} catch {
    Write-Host "`nBUILD FAILED" -ForegroundColor Red
    Write-Host ($_ | Out-String) -ForegroundColor Red
    Write-Host $_.ScriptStackTrace -ForegroundColor DarkGray
} finally {
    # Restore process environment even when invoked from an existing shell.
    $env:Path = $originalPath
    [Environment]::SetEnvironmentVariable('INCLUDE', $originalInclude, 'Process')
    [Environment]::SetEnvironmentVariable('OPENHASHTAB_VCTOOLS', $originalVcTools, 'Process')
    [Environment]::SetEnvironmentVariable('OPENHASHTAB_SDKROOT', $originalSdkRoot, 'Process')
    [Environment]::SetEnvironmentVariable('OPENHASHTAB_SDKVERSION', $originalSdkVersion, 'Process')
    [Net.ServicePointManager]::SecurityProtocol = $originalSecurityProtocol
    if (-not $NoPause -and -not $skipPause) {
        try { Write-Host "`nPress Enter to exit..." -ForegroundColor Yellow; $null = Read-Host }
        catch { Write-Host 'Interactive pause unavailable.' }
    }
}
exit $exitCode
