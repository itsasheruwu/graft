[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [switch]$Run,
    [switch]$Verify,
    [switch]$Test,
    [switch]$StopRunning,
    [string]$BuildDirectory = 'build'
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$build = Join-Path $root $BuildDirectory
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer was not found. Install Visual Studio with Desktop development with C++.' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 tools were not found. Add Desktop development with C++ in Visual Studio Installer.' }
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if (-not $cmake) { throw 'CMake is required. Install the Visual Studio C++ CMake tools component.' }
function Resolve-Package([string]$Id, [string]$Version) {
    $idLower = $Id.ToLowerInvariant()
    $cacheRoot = if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { Join-Path $env:USERPROFILE '.nuget\packages' }
    $cached = Join-Path $cacheRoot "$idLower\$Version"
    if (Test-Path -LiteralPath (Join-Path $cached "$idLower.nuspec")) { return $cached }
    $local = Join-Path $root ".packages\$idLower\$Version"
    if (Test-Path -LiteralPath (Join-Path $local "$idLower.nuspec")) { return $local }
    Write-Host "Restoring $Id $Version from the official NuGet feed..."
    New-Item -ItemType Directory -Path $local -Force | Out-Null
    $archive = Join-Path $local 'package.zip'
    Invoke-WebRequest -Uri "https://api.nuget.org/v3-flatcontainer/$idLower/$Version/$idLower.$Version.nupkg" -OutFile $archive
    Expand-Archive -LiteralPath $archive -DestinationPath $local -Force
    Remove-Item -LiteralPath $archive
    return $local
}
$packages = @{
    WEBVIEW = Resolve-Package 'Microsoft.Web.WebView2' '1.0.3179.45'
    WINUI = Resolve-Package 'Microsoft.WindowsAppSDK.WinUI' '1.8.260224000'
    FOUNDATION = Resolve-Package 'Microsoft.WindowsAppSDK.Foundation' '1.8.260222000'
    INTERACTIVE = Resolve-Package 'Microsoft.WindowsAppSDK.InteractiveExperiences' '1.8.260125001'
    RUNTIME = Resolve-Package 'Microsoft.WindowsAppSDK.Runtime' '1.8.260317003'
}
$exe = Join-Path $build "$Configuration\Graft.exe"
$instances = @(Get-Process -Name Graft -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe })
if ($instances.Count) {
    if (-not $StopRunning) { throw 'Graft is running. Close it or pass -StopRunning to rebuild this instance.' }
    $instances | Stop-Process
}
$configure = @('-S', $root, '-B', $build, '-G', 'NMake Makefiles', '-DCMAKE_SYSTEM_VERSION=10.0.26100.0', "-DCMAKE_BUILD_TYPE=$Configuration", "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=$(Join-Path $build $Configuration)")
foreach ($package in $packages.GetEnumerator()) { $configure += "-DGRAFT_$($package.Key)_ROOT=$($package.Value)" }
& $cmake.Source @configure
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed: $LASTEXITCODE" }
& $cmake.Source --build $build --config $Configuration
if ($LASTEXITCODE -ne 0) { throw "Build failed: $LASTEXITCODE" }
Write-Host "Built $exe"
if ($Test) {
    & ctest --test-dir $build --output-on-failure -C $Configuration
    if ($LASTEXITCODE -ne 0) { throw "Tests failed: $LASTEXITCODE" }
}
if ($Run -or $Verify) {
    $process = Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -PassThru
    if ($Verify) {
        $deadline = (Get-Date).AddSeconds(30)
        do {
            Start-Sleep -Milliseconds 300
            $process.Refresh()
            if ($process.HasExited) { throw "Graft exited during launch with code $($process.ExitCode)." }
        } while ($process.MainWindowHandle -eq 0 -and (Get-Date) -lt $deadline)
        if ($process.MainWindowHandle -eq 0) { throw 'Graft launched without a top-level window.' }
        if ($process.MainWindowTitle -ne 'Graft') { throw "Unexpected startup window: '$($process.MainWindowTitle)'." }
        if (-not $process.Responding) { throw 'Graft window is not responding.' }
        Write-Host "Verified responsive window: '$($process.MainWindowTitle)' (PID $($process.Id), HWND $($process.MainWindowHandle))."
    }
}
