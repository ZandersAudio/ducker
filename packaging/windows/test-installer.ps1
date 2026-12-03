<#
    Tests the Windows installer the way a user would use it, silently:
    everything installed, each part where hosts and Windows look for it, then
    uninstalled with nothing left behind; then the VST3 alone.

    It installs into this computer's Program Files, so it is for CI runners:

        ./packaging/windows/test-installer.ps1 -Installer dist/Ducker-Windows-v<version>-Setup.exe
#>
param (
    [Parameter(Mandatory)] [string] $Installer
)

$ErrorActionPreference = 'Stop'
$Installer = (Resolve-Path $Installer).Path
$log = Join-Path ([IO.Path]::GetTempPath()) 'ducker-setup.log'

$appDir        = Join-Path $env:ProgramFiles 'ZandersAudio\Ducker'
$vst3          = Join-Path $env:CommonProgramFiles 'VST3\Ducker.vst3'
$aax           = Join-Path $env:CommonProgramFiles 'Avid\Audio\Plug-Ins\Ducker.aaxplugin'
$startMenu     = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'Ducker'
$uninstallLink = Join-Path $startMenu 'Uninstall Ducker.lnk'
$uninstallKey  = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{D17B9F9E-3566-4C34-9F97-23D3ECAE83F8}_is1'

# Each part a choice of components installs, and a file that shows it's there.
$parts = @(
    @{ Component = 'vst3';       Path = Join-Path $vst3 'Contents\x86_64-win\Ducker.vst3' }
    @{ Component = 'aax';        Path = Join-Path $aax 'Contents\x64\Ducker.aaxplugin' }
    @{ Component = 'standalone'; Path = Join-Path $appDir 'Ducker.exe' }
    @{ Component = 'standalone'; Path = Join-Path $startMenu 'Ducker.lnk' }
)

function Install-Plugin ([string] $Components) {
    $arguments = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$log`"")
    if ($Components) { $arguments += "/COMPONENTS=$Components" }
    $setup = Start-Process -FilePath $Installer -ArgumentList $arguments -Wait -PassThru
    if ($setup.ExitCode -ne 0) {
        Get-Content $log -ErrorAction SilentlyContinue
        throw "Setup exited with $($setup.ExitCode)"
    }
}

function Uninstall-Plugin {
    $uninstaller = Join-Path $appDir 'unins000.exe'
    if (-not (Test-Path $uninstaller)) { throw "No uninstaller at $uninstaller" }
    Start-Process -FilePath $uninstaller -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait | Out-Null
    # The uninstaller hands over to a copy of itself in Temp and can return
    # before that one is done, so wait for its work to show (Assert-Gone then
    # names anything still there after 2 minutes).
    $deadline = (Get-Date).AddMinutes(2)
    while (((Test-Path $appDir) -or (Test-Path $uninstallKey)) -and (Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 500
    }
}

function Assert-Installed ([string[]] $Components) {
    foreach ($part in $parts) {
        $present = Test-Path $part.Path
        $wanted  = $Components -contains $part.Component
        if ($present -ne $wanted) {
            throw "$($part.Path) is $(if ($present) { 'there' } else { 'missing' }) with components: $($Components -join ', ')"
        }
    }
    if ($Components -and -not (Test-Path $uninstallLink)) { throw "No Start menu uninstaller at $uninstallLink" }
    Write-Host "  installed as chosen: $(if ($Components) { $Components -join ', ' } else { 'nothing' })"
}

function Assert-Gone {
    Assert-Installed @()
    foreach ($folder in @($vst3, $aax, $appDir, $startMenu)) {
        if (Test-Path $folder) { throw "$folder is left behind after uninstalling" }
    }
    if (Test-Path $uninstallKey) { throw 'Its Settings > Apps entry is left behind after uninstalling' }
    Write-Host '  uninstalled: no files, folders, Start menu entries or Apps entry left'
}

if ((Test-Path $uninstallKey) -or (Test-Path $appDir)) { throw 'Ducker is already installed on this computer' }

Write-Host 'Everything (the default):'
Install-Plugin
Assert-Installed @('vst3', 'aax', 'standalone')
$entry = Get-ItemProperty $uninstallKey
if ($entry.DisplayName -ne 'Ducker' -or -not $entry.DisplayVersion) {
    throw "The Settings > Apps entry is '$($entry.DisplayName)' $($entry.DisplayVersion)"
}
Write-Host "  listed in Settings > Apps as $($entry.DisplayName) $($entry.DisplayVersion)"
Uninstall-Plugin
Assert-Gone

Write-Host 'The VST3 alone:'
Install-Plugin 'vst3'
Assert-Installed @('vst3')
Uninstall-Plugin
Assert-Gone

Write-Host 'The installer works.'
