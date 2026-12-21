# SPDX-License-Identifier: CC0-1.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $StagingParent,
    [Parameter(Mandatory)] [string] $RepositoryRoot,
    [Parameter(Mandatory)] [string] $OfficialIco,
    [Parameter(Mandatory)] [string] $OutputDirectory,
    [Parameter(Mandatory)] [string] $BuildInputs
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$heads = @(Get-ChildItem -LiteralPath $StagingParent -Directory | Where-Object {
    (Test-Path -LiteralPath (Join-Path $_.FullName 'KritaEX.exe') -PathType Leaf) -and
    (Test-Path -LiteralPath (Join-Path $_.FullName 'bin\krita.exe') -PathType Leaf)
})
if ($heads.Count -ne 1) { throw 'Expected exactly one verified portable extraction' }
$script = Join-Path $RepositoryRoot 'packaging\windows\installer\KritaEX.iss'
$license = Join-Path $RepositoryRoot 'COPYING'
foreach ($required in @($script, $license, $BuildInputs, $OfficialIco)) {
    if (!(Test-Path -LiteralPath $required -PathType Leaf)) { throw "Missing installer input: $required" }
}
$revision = (git -C $RepositoryRoot rev-parse HEAD).Trim()
if ($revision -notmatch '^[0-9a-f]{40}$' -or $revision -cne $env:GITHUB_SHA) {
    throw 'Installer source does not match the workflow revision'
}
$sourceUrl = "https://github.com/lordbloxx/krita/tree/$revision"
$sourceArchive = "https://github.com/lordbloxx/krita/archive/$revision.zip"
$stage = $heads[0].FullName
$licenseText = Join-Path $stage 'COPYING.txt'
Copy-Item -LiteralPath $license -Destination $licenseText
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'LICENSES') -Destination (Join-Path $stage 'KritaEX-LICENSES') -Recurse
Copy-Item -LiteralPath $BuildInputs -Destination (Join-Path $stage 'BUILD-INPUTS.txt')
@(
    'KritaEX 0.7: unofficial Krita derivative.'
    "Exact source and build scripts: $sourceUrl"
    "Source archive: $sourceArchive"
    'See COPYING.txt, KritaEX-LICENSES and the license notices alongside bundled dependencies.'
    'See BUILD-INPUTS.txt for the recorded build-dependency revisions.'
) | Set-Content -LiteralPath (Join-Path $stage 'CORRESPONDING-SOURCE.txt') -Encoding utf8

$null = New-Item -ItemType Directory -Path $OutputDirectory -Force
# GitHub's Windows 2025 inventory does not guarantee ISCC. Install the pinned
# upstream compiler and verify bytes before execution, not a moving package alias.
$compilerVersion = '6.7.4'
$compilerSha256 = 'a549929319f9120716677c685535ca4671e4b937b5fdc87e2585f32d8eb30e8c'
$compilerUrl = 'https://github.com/jrsoftware/issrc/releases/download/is-6_7_4/innosetup-6.7.4.exe'
$compilerBootstrap = Join-Path $OutputDirectory 'innosetup-bootstrap.exe'
$compilerDir = Join-Path $OutputDirectory 'inno-compiler'
$ProgressPreference = 'SilentlyContinue'
Invoke-WebRequest -Uri $compilerUrl -OutFile $compilerBootstrap
if ((Get-FileHash -LiteralPath $compilerBootstrap -Algorithm SHA256).Hash -ine $compilerSha256) {
    throw 'Inno Setup compiler download failed SHA256 verification'
}
$bootstrap = Start-Process -PassThru -FilePath $compilerBootstrap -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/DIR="{0}"' -f $compilerDir))
if (!$bootstrap.WaitForExit(180000)) { $bootstrap.Kill($true); throw 'Inno Setup compiler installation timed out' }
if ($bootstrap.ExitCode -ne 0) { throw "Inno Setup compiler installation returned $($bootstrap.ExitCode)" }
$compiler = Join-Path $compilerDir 'ISCC.exe'
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) { throw 'Inno Setup command-line compiler missing after installation' }
Write-Host "Inno Setup compiler: $((Get-Item -LiteralPath $compiler).VersionInfo.FileVersion)"
$output = Join-Path $OutputDirectory 'KritaEX-v0.7-Setup.exe'
if (!(Test-Path -LiteralPath (Join-Path $compilerDir 'ISPP.dll') -PathType Leaf)) {
    throw 'Inno Setup Preprocessor missing from the pinned compiler installation'
}
# ISCC 6.7.4 accepts /Dname=value for preprocessor definitions.
& $compiler "/DStageRoot=$stage" "/DSetupIco=$OfficialIco" "/DOutputRoot=$OutputDirectory" "/DSourceUrl=$sourceUrl" "/DLicenseTxt=$licenseText" $script
if (!(Test-Path -LiteralPath $output -PathType Leaf)) { throw 'Inno Setup output missing' }

$installDir = Join-Path $OutputDirectory 'Installer Smoke App'
if (Test-Path -LiteralPath $installDir) { throw 'Refusing to use a pre-existing smoke directory' }
$startMenuLink = Join-Path ([Environment]::GetFolderPath('Programs')) 'KritaEX.lnk'
$desktopLink = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) 'KritaEX.lnk'
if ((Test-Path -LiteralPath $startMenuLink) -or (Test-Path -LiteralPath $desktopLink)) {
    throw 'Refusing to test on a profile with existing KritaEX shortcuts'
}
$setupLog = Join-Path $OutputDirectory 'setup.log'
$p = Start-Process -PassThru -FilePath $output -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=desktopicon', ('/DIR="{0}"' -f $installDir), ('/LOG="{0}"' -f $setupLog))
if (!$p.WaitForExit(180000)) { $p.Kill($true); throw 'KritaEX installer timed out' }
if ($p.ExitCode -ne 0) { throw "Setup returned $($p.ExitCode)" }
$launcher = Join-Path $installDir 'KritaEX.exe'
$icon = Join-Path $installDir 'KritaEX.ico'
foreach ($sourceFile in (Get-ChildItem -LiteralPath $stage -Recurse -File -Force)) {
    $relative = [IO.Path]::GetRelativePath($stage, $sourceFile.FullName)
    $installedFile = Join-Path $installDir $relative
    if (!(Test-Path -LiteralPath $installedFile -PathType Leaf) -or
        (Get-FileHash -LiteralPath $sourceFile.FullName).Hash -cne (Get-FileHash -LiteralPath $installedFile).Hash) {
        throw "Installed payload differs: $relative"
    }
}
if (!(Test-Path -LiteralPath $icon -PathType Leaf) -or
    (Get-FileHash -LiteralPath $icon).Hash -cne (Get-FileHash -LiteralPath $OfficialIco).Hash) { throw 'Installed shortcut icon differs' }
$shell = New-Object -ComObject WScript.Shell
foreach ($link in @($startMenuLink, $desktopLink)) {
    if (!(Test-Path -LiteralPath $link -PathType Leaf)) { throw "Shortcut missing: $link" }
    $shortcut = $shell.CreateShortcut($link)
    if ($shortcut.TargetPath -ine $launcher -or ($shortcut.IconLocation -replace ',\s*-?\d+$', '') -ine $icon) {
        throw "Incorrect shortcut target or icon: $link"
    }
}

$originalPath = $env:PATH
$originalQpa = $env:QT_QPA_PLATFORM
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $env:QT_QPA_PLATFORM = 'windows'
    $versionLog = Join-Path $OutputDirectory 'installed-version.log'
    $p = Start-Process -PassThru -FilePath $launcher -ArgumentList '--version' -WorkingDirectory $installDir -RedirectStandardOutput $versionLog -RedirectStandardError (Join-Path $OutputDirectory 'installed-version-error.log')
    if (!$p.WaitForExit(60000)) { $p.Kill($true); throw 'Installed launcher timed out' }
    if ($p.ExitCode -ne 0 -or (Get-Content -LiteralPath $versionLog -Raw) -notmatch '\d+\.\d+\.\d+') {
        throw "Installed launcher failed: $($p.ExitCode)"
    }
} finally {
    $env:PATH = $originalPath
    $env:QT_QPA_PLATFORM = $originalQpa
}
# A version query exits before creating the main window. Exercise first launch
# through the installed launcher with a separate profile and no test arguments.
$application = Join-Path $installDir 'bin\krita.exe'
$firstRunProfile = Join-Path $OutputDirectory 'first-launch-profile'
$savedEnv = @{}
foreach ($name in @('PATH', 'APPDATA', 'LOCALAPPDATA', 'QT_QPA_PLATFORM', 'NOSPLASH', 'KRITAEX_STARTUP_TRACE', 'KRITAEX_NATIVE_UI_SMOKE')) {
    $savedEnv[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
$started = $null
$firstLaunchNeutral = $false
function Get-SmokeGuiProcess {
    Get-Process -Name 'krita' -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -ieq $application }
}
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $env:APPDATA = Join-Path $firstRunProfile 'Roaming'
    $env:LOCALAPPDATA = Join-Path $firstRunProfile 'Local'
    $null = New-Item -ItemType Directory -Force -Path $env:APPDATA,$env:LOCALAPPDATA
    Remove-Item Env:QT_QPA_PLATFORM, Env:NOSPLASH -ErrorAction SilentlyContinue
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Text;
public static class KritaExSmokeWindow {
    public sealed class Window {
        public IntPtr Handle { get; set; }
        public string Title { get; set; }
        public string ClassName { get; set; }
        public int Width { get; set; }
        public int Height { get; set; }
        public bool Resizable { get; set; }
        public bool Enabled { get; set; }
    }
    private delegate bool WindowCallback(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumWindows(WindowCallback callback, IntPtr data);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetWindowText(IntPtr window, StringBuilder text, int length);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr window, StringBuilder text, int length);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] private static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll", EntryPoint="GetWindowLongW")] private static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll", SetLastError = true, ExactSpelling = true)] public static extern bool PostMessageW(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    public static Window[] ForProcess(uint pid) {
        var result = new List<Window>();
        EnumWindows((handle, data) => {
            uint owner;
            GetWindowThreadProcessId(handle, out owner);
            Rect rect;
            if (owner != pid || !IsWindowVisible(handle) || !GetWindowRect(handle, out rect)) return true;
            var title = new StringBuilder(512);
            var className = new StringBuilder(128);
            GetWindowText(handle, title, title.Capacity);
            GetClassName(handle, className, className.Capacity);
            result.Add(new Window {
                Handle = handle, Title = title.ToString(), ClassName = className.ToString(),
                Width = rect.Right - rect.Left, Height = rect.Bottom - rect.Top,
                Enabled = IsWindowEnabled(handle), Resizable = (GetWindowLong(handle, -16) & 0x00040000) != 0
            });
            return true;
        }, IntPtr.Zero);
        return result.ToArray();
    }
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int command);
    [DllImport("user32.dll", SetLastError=true)] public static extern bool SetWindowPos(
        IntPtr h, IntPtr after, int x, int y, int width, int height, uint flags);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool GetExitCodeProcess(IntPtr process, out uint exitCode);
}
'@
    # Two launches through the installed shortcut entry point, in the same
    # profile, separate first-time resource indexing from ordinary startup.
    # These are measurements on the runner, not a 4 GB device benchmark.
    foreach ($launch in @(
        @{ Label = 'first-launch'; Phases = 'startup-phases' },
        @{ Label = 'warm-launch'; Phases = 'warm-startup-phases' }
    )) {
        $firstRunLog = Join-Path $OutputDirectory "installed-version-$($launch.Label).log"
        $env:KRITAEX_STARTUP_TRACE = Join-Path $OutputDirectory "installed-version-$($launch.Phases).log"
        $started = Start-Process -PassThru -FilePath $launcher -WorkingDirectory $installDir
        $timer = [Diagnostics.Stopwatch]::StartNew()
        $gui = $null
        $workspace = $null
        $lastWindows = ''
        do {
            $candidates = @(Get-SmokeGuiProcess)
            foreach ($candidate in $candidates) {
                # Windows may report the splash as Process.MainWindowHandle. Check
                # the actual visible windows owned by the installed application.
                $windows = @([KritaExSmokeWindow]::ForProcess([uint32]$candidate.Id))
                $description = ($windows | Format-Table Handle,Title,ClassName,Width,Height,Resizable,Enabled -AutoSize | Out-String).Trim()
                if ($description -ne $lastWindows) {
                    "After $($timer.ElapsedMilliseconds) ms, PID $($candidate.Id):", $description |
                        Add-Content -LiteralPath $firstRunLog -Encoding utf8
                    $lastWindows = $description
                }
                $workspace = $windows | Where-Object {
                    $_.Title -match 'Krita\s*EX' -and $_.Enabled -and $_.Resizable -and $_.Width -ge 320 -and $_.Height -ge 240
                } | Sort-Object { $_.Width * $_.Height } -Descending | Select-Object -First 1
                if ($workspace -and $candidate.Responding) {
                    $gui = $candidate
                    break
                }
            }
            if (!$gui) { Start-Sleep -Milliseconds 300 }
        } while (!$gui -and $timer.Elapsed.TotalSeconds -lt 150)
        if (!$gui) {
            $candidates | Format-List Id,MainWindowHandle,MainWindowTitle,Responding | Out-File $firstRunLog -Append
            throw "Installed $($launch.Label) did not show a responsive KritaEX workspace"
        }
        $windowHandle = $workspace.Handle
        $gui.Refresh()
        $startupMs = $timer.ElapsedMilliseconds
        $workingMiB = [Math]::Round($gui.WorkingSet64 / 1MB, 1)
        $peakWorkingMiB = [Math]::Round($gui.PeakWorkingSet64 / 1MB, 1)
        $privateMiB = [Math]::Round($gui.PrivateMemorySize64 / 1MB, 1)
        "Window: $($workspace.Title); startup: $startupMs ms; working set: $workingMiB MiB; peak working set: $peakWorkingMiB MiB; private bytes: $privateMiB MiB" |
            Add-Content -LiteralPath $firstRunLog -Encoding utf8
        Write-Host "Installed workspace ($($launch.Label)): $startupMs ms; working set $workingMiB MiB, peak $peakWorkingMiB MiB, private $privateMiB MiB"
        if ($launch.Label -eq 'first-launch') {
            # Print only KritaEX's own window, including the native frame. Avoid desktop
            # captures and do not mistake a runner with unavailable window pixels for proof.
            try {
                Add-Type -AssemblyName System.Drawing.Common
                $rect = [KritaExSmokeWindow+Rect]::new()
                if (![KritaExSmokeWindow]::GetWindowRect($windowHandle, [ref]$rect)) { throw 'Window size unavailable' }
                $width = $rect.Right - $rect.Left
                $height = $rect.Bottom - $rect.Top
                if ($width -lt 320 -or $height -lt 240 -or $width -gt 4096 -or $height -gt 4096) {
                    throw "Unexpected window size: $width x $height"
                }
                $bitmap = [Drawing.Bitmap]::new($width, $height)
                try {
                    $graphics = [Drawing.Graphics]::FromImage($bitmap)
                    try {
                        $dc = $graphics.GetHdc()
                        try { $ok = [KritaExSmokeWindow]::PrintWindow($windowHandle, $dc, 2) }
                        finally { $graphics.ReleaseHdc($dc) }
                    } finally { $graphics.Dispose() }
                    if (!$ok) { throw 'PrintWindow did not return pixels' }
                    $samples = for ($i = 1; $i -lt 8; ++$i) {
                        for ($j = 1; $j -lt 8; ++$j) {
                            $bitmap.GetPixel([int]($i * $width / 8), [int]($j * $height / 8)).ToArgb()
                        }
                    }
                    if (@($samples | Select-Object -Unique).Count -lt 3) { throw 'Window capture was blank' }
                    $bitmap.Save((Join-Path $OutputDirectory 'installed-first-launch.png'), [Drawing.Imaging.ImageFormat]::Png)
                    # Validate the redesigned solid neutral background. The red
                    # maple-leaf icon is permitted, but red-tinted surfaces are not.
                    $neutral = 0
                    $total = 0
                    for ($y = [int]($height * 0.10); $y -lt [int]($height * 0.90); $y += 4) {
                        for ($x = [int]($width * 0.15); $x -lt [int]($width * 0.85); $x += 4) {
                            $pixel = $bitmap.GetPixel($x, $y)
                            ++$total
                            if ($pixel.R -ge 12 -and $pixel.R -le 75 -and
                                [Math]::Abs([int]$pixel.R - [int]$pixel.G) -le 6 -and
                                [Math]::Abs([int]$pixel.G - [int]$pixel.B) -le 6) { ++$neutral }
                        }
                    }
                    $firstLaunchNeutral = $total -gt 0 -and $neutral -gt ($total * 0.45)
                    Add-Content -LiteralPath $firstRunLog -Value "Project picker neutral dark samples: $neutral/$total"
                } finally { $bitmap.Dispose() }
            } catch {
                Add-Content -LiteralPath $firstRunLog -Value "Capture unavailable: $_"
                Write-Warning "First-launch window capture unavailable: $_"
            }
        }
        if ($launch.Label -eq 'first-launch') {
            # Exercise the user's 1366x768 laptop work area and a smaller
            # restored window, without minimizing to force a repaint.
            [void][KritaExSmokeWindow]::ShowWindow($windowHandle, 9)
            foreach ($target in @(@{Width=1366; Height=720}, @{Width=1000; Height=640})) {
                if (![KritaExSmokeWindow]::SetWindowPos($windowHandle, [IntPtr]::Zero, 0, 0,
                        $target.Width, $target.Height, 0x16)) {
                    throw "Could not resize the installed workspace"
                }
                Start-Sleep -Milliseconds 800
                $gui.Refresh()
                if ($gui.HasExited -or !$gui.Responding) { throw "Workspace stopped responding after resize" }
                $rect = [KritaExSmokeWindow+Rect]::new()
                if (![KritaExSmokeWindow]::GetWindowRect($windowHandle, [ref]$rect)) { throw 'Resized geometry unavailable' }
                $width = $rect.Right - $rect.Left
                $height = $rect.Bottom - $rect.Top
                if ($width -gt ($target.Width + 16) -or $height -gt ($target.Height + 16)) {
                    throw "Workspace minimum size exceeds requested $($target.Width)x$($target.Height): ${width}x${height}"
                }
                $bitmap = [Drawing.Bitmap]::new($width, $height)
                try {
                    $graphics = [Drawing.Graphics]::FromImage($bitmap)
                    try {
                        $dc = $graphics.GetHdc()
                        try { $ok = [KritaExSmokeWindow]::PrintWindow($windowHandle, $dc, 2) }
                        finally { $graphics.ReleaseHdc($dc) }
                    } finally { $graphics.Dispose() }
                    if (!$ok) { throw 'Resized window did not return pixels' }
                    $neutral = 0
                    $total = 0
                    $colors = [Collections.Generic.HashSet[int]]::new()
                    for ($y = 8; $y -lt ($height - 8); $y += 8) {
                        for ($x = 8; $x -lt ($width - 8); $x += 8) {
                            $pixel = $bitmap.GetPixel($x, $y)
                            [void]$colors.Add($pixel.ToArgb())
                            ++$total
                            if ($pixel.R -ge 12 -and $pixel.R -le 75 -and
                                [Math]::Abs([int]$pixel.R - [int]$pixel.G) -le 6 -and
                                [Math]::Abs([int]$pixel.G - [int]$pixel.B) -le 6) { ++$neutral }
                        }
                    }
                    if ($colors.Count -lt 3 -or $neutral -lt ($total * 0.40)) { throw "Blank project picker after resize to ${width}x${height}" }
                    $bitmap.Save((Join-Path $OutputDirectory "installed-picker-${width}x${height}.png"), [Drawing.Imaging.ImageFormat]::Png)
                    Write-Host "Responsive project picker at ${width}x${height}; neutral dark samples: $neutral/$total"
                } finally { $bitmap.Dispose() }
            }
        }
        # Get-Process discovers an existing child and may otherwise discard its
        # last system handle before ExitCode is read. Keep it open across GUI shutdown.
        $processHandle = $gui.Handle
        $gui.Refresh()
        $closePosted = [KritaExSmokeWindow]::PostMessageW($windowHandle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
        Add-Content -LiteralPath $firstRunLog -Value "Close request posted: $closePosted; PID: $($gui.Id)"
        if (!$gui.WaitForExit(30000)) {
            $gui.Refresh()
            Add-Content -LiteralPath $firstRunLog -Value "Still running: title='$($gui.MainWindowTitle)'; HWND=$($gui.MainWindowHandle); responding=$($gui.Responding)"
            throw "Installed $($launch.Label) did not exit after closing its workspace"
        }
        [uint32]$exitCode = 0
        if (![KritaExSmokeWindow]::GetExitCodeProcess($processHandle, [ref]$exitCode)) {
            $errorCode = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
            throw "Could not verify the installed KritaEX exit code (Windows error $errorCode)"
        }
        Add-Content -LiteralPath $firstRunLog -Value "Exit code: $exitCode"
        $gui.Dispose()
        if (!$closePosted -or $exitCode -ne 0) {
            throw "Installed $($launch.Label) did not close cleanly (exit code $exitCode)"
        }
    }
    $uiDirectory = Join-Path $OutputDirectory 'native-ui'
    $null = New-Item -ItemType Directory -Force -Path $uiDirectory
    $env:KRITAEX_NATIVE_UI_SMOKE = $uiDirectory
    $started = Start-Process -PassThru -FilePath $application -WorkingDirectory $installDir -ArgumentList '--nosplash' -RedirectStandardOutput (Join-Path $uiDirectory 'stdout.log') -RedirectStandardError (Join-Path $uiDirectory 'stderr.log')
    if (!$started.WaitForExit(180000)) { $started.Kill($true); throw 'Native UI project/brush smoke timed out' }
    if ($started.ExitCode -ne 0) {
        Get-Content (Join-Path $uiDirectory 'stderr.log') -ErrorAction SilentlyContinue
        throw "Native UI project/brush smoke failed ($($started.ExitCode))"
    }
    foreach ($capture in @('home.png','drawing.png','animation.png','animation-small.png')) {
        if (!(Test-Path -LiteralPath (Join-Path $uiDirectory $capture) -PathType Leaf)) {
            throw "Native UI capture missing: $capture"
        }
    }
    Remove-Item Env:KRITAEX_NATIVE_UI_SMOKE -ErrorAction SilentlyContinue
} finally {
    foreach ($process in @(Get-SmokeGuiProcess)) { if (!$process.HasExited) { $process.Kill($true) } }
    if ($started -and !$started.HasExited) { $started.Kill($true) }
    foreach ($name in $savedEnv.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedEnv[$name], 'Process')
    }
}

$marker = Join-Path $installDir 'keep-user-file.txt'
'do not delete' | Set-Content -LiteralPath $marker
$uninstaller = @(Get-ChildItem -LiteralPath $installDir -Filter 'unins*.exe' -File)
if ($uninstaller.Count -ne 1) { throw 'Expected one uninstaller' }
$uninstallLog = Join-Path $OutputDirectory 'uninstall.log'
$p = Start-Process -PassThru -FilePath $uninstaller[0].FullName -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="{0}"' -f $uninstallLog))
if (!$p.WaitForExit(180000)) { $p.Kill($true); throw 'KritaEX uninstaller timed out' }
if ($p.ExitCode -ne 0 -or (Test-Path -LiteralPath $launcher) -or (Test-Path -LiteralPath $icon) -or
    (Test-Path -LiteralPath $startMenuLink) -or (Test-Path -LiteralPath $desktopLink) -or
    !(Test-Path -LiteralPath $marker -PathType Leaf)) { throw "Uninstall verification failed: $($p.ExitCode)" }

if (!$firstLaunchNeutral) {
    throw 'A clean install did not show the KritaEX neutral dark welcome theme'
}

$sourceZip = Join-Path $OutputDirectory 'KritaEX-v0.7-Source.zip'
git -C $RepositoryRoot archive --format=zip "--output=$sourceZip" '--prefix=KritaEX-v0.7/' $revision
foreach ($file in @($output, $sourceZip)) {
    (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash | Set-Content -LiteralPath "$file.sha256"
}
$installerInputs = Join-Path $OutputDirectory 'BUILD-INPUTS.txt'
Copy-Item -LiteralPath $BuildInputs -Destination $installerInputs
"InnoSetup=$compilerVersion (SHA256 $compilerSha256)" | Add-Content -LiteralPath $installerInputs
Write-Host "Unsigned installer smoke passed: $((Get-Item -LiteralPath $output).Length) bytes"
