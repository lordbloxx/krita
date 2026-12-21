# SPDX-License-Identifier: CC0-1.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $PreviousRoot,
    [Parameter(Mandatory)] [string] $Setup,
    [Parameter(Mandatory)] [string] $OutputDirectory
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'This test needs a disposable GitHub-hosted Windows runner.' }
$profilePath = Join-Path ([Environment]::GetFolderPath('ApplicationData')) 'krita'
$configPath = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'kritarc'
$fixture = Join-Path $PreviousRoot 'share\krita\paintoppresets\Krita_EX_Ink.kpp'
$profileTest = Join-Path $PSScriptRoot 'kritaex-upgrade-profile.py'
$install = Join-Path $OutputDirectory 'installed'
if (Test-Path -LiteralPath $install) { throw 'Upgrade installation path already exists' }
$null = New-Item -ItemType Directory -Path $OutputDirectory -Force
python $profileTest seed $profilePath $configPath $fixture

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class KritaExUpgradeWindow {
    [DllImport("user32.dll")] public static extern int GetWindowLongW(IntPtr hWnd, int index);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint message, IntPtr wParam, IntPtr lParam);
}
'@

function Assert-ProfileOpens([string] $Root, [string] $Phase) {
    $exe = Join-Path $Root 'bin\krita.exe'
    $process = Start-Process -PassThru -FilePath $exe -WorkingDirectory $Root -ArgumentList '--nosplash'
    $timer = [Diagnostics.Stopwatch]::StartNew()
    try {
        do {
            Start-Sleep -Milliseconds 250
            $process.Refresh()
            if ($process.HasExited) { throw "$Phase exited early ($($process.ExitCode))" }
            $handle = $process.MainWindowHandle
            if ($handle -ne [IntPtr]::Zero -and $process.Responding -and
                $process.MainWindowTitle -match 'Krita\s*EX' -and
                ([KritaExUpgradeWindow]::GetWindowLongW($handle, -16) -band 0x00040000)) {
                break
            }
            $handle = [IntPtr]::Zero
        } while ($timer.Elapsed.TotalSeconds -lt 180)
        if ($handle -eq [IntPtr]::Zero) { throw "$Phase did not reach its working window" }
        if (![KritaExUpgradeWindow]::PostMessageW($handle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) -or
            !$process.WaitForExit(30000) -or $process.ExitCode -ne 0) {
            throw "$Phase did not close cleanly"
        }
        Write-Host "$Phase opened and closed cleanly"
    } finally {
        if (!$process.HasExited) { $process.Kill($true) }
        $process.Dispose()
    }
    python $profileTest verify $profilePath $configPath $fixture
}

Assert-ProfileOpens $PreviousRoot 'v0.5 portable baseline'
$installerLog = Join-Path $OutputDirectory 'upgrade-setup.log'
$p = Start-Process -PassThru -FilePath $Setup -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/DIR="{0}"' -f $install), ('/LOG="{0}"' -f $installerLog))
if (!$p.WaitForExit(180000)) { $p.Kill($true); throw 'Upgrade setup timed out' }
if ($p.ExitCode -ne 0) { throw "Upgrade setup returned $($p.ExitCode)" }
Assert-ProfileOpens $install 'v0.6 installed on v0.5 profile'
Assert-ProfileOpens $install 'v0.6 restarted on v0.5 profile'
