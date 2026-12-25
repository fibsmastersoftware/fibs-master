# Build FIBS Master with the installed VS Build Tools (CMake + Ninja), then run tests.
#   .\build.ps1            Release build + tests
#   .\build.ps1 -Debug     Debug build + tests
#   .\build.ps1 -NoTests   skip tests
#   .\build.ps1 -Installer also makes the Windows installer in .\dist (needs Inno Setup 6)
#   .\build.ps1 -NoInstall build and test only: bin\ (perhaps in use) is left alone
# The finished game is copied to .\bin\FIBSMaster.exe (plus dicetest.exe, the neural net and the licence).
param([switch]$Debug, [switch]$NoTests, [switch]$NoInstall, [switch]$Installer)
$ErrorActionPreference = 'Continue'   # native tools write progress to stderr

$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * `
      -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { Write-Error 'Visual Studio C++ build tools not found.'; exit 1 }
if (-not $env:VCToolsInstallDir) {
    Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' 2>$null | Out-Null
}

$cfg = if ($Debug) { 'Debug' } else { 'Release' }
# MSVC has trouble with paths over 260 characters; use a short build folder if the project path is long.
$buildRoot = if ($PSScriptRoot.Length -gt 80) { Join-Path $env:TEMP 'FIBSMaster-build' } else { Join-Path $PSScriptRoot 'build' }
$dir = Join-Path $buildRoot $cfg

cmd /c "cmake -S `"$PSScriptRoot`" -B `"$dir`" -G Ninja -DCMAKE_BUILD_TYPE=$cfg 2>&1"
if ($LASTEXITCODE) { Write-Error 'CMake configure failed'; exit 1 }
cmd /c "cmake --build `"$dir`" 2>&1"
if ($LASTEXITCODE) { Write-Error 'Build failed'; exit 1 }

$bin = Join-Path $PSScriptRoot 'bin'
if ($NoInstall) {
    # the automated tests run the exe in the build folder: it needs the weights next to it
    Copy-Item "$PSScriptRoot\third_party\gnubg-nn\nngnubg.weights" $dir -Force
} else {
    New-Item -ItemType Directory -Force $bin | Out-Null
    # a running copy can't be overwritten, but it can be renamed: it carries on, and the next start is the new one
    if (Test-Path "$bin\FIBSMaster.exe") {
        Rename-Item "$bin\FIBSMaster.exe" ('FIBSMaster.old-{0:yyyyMMdd-HHmmss}.exe' -f (Get-Date))
    }
    Copy-Item "$dir\FIBSMaster.exe", "$dir\dicetest.exe", "$PSScriptRoot\third_party\gnubg-nn\nngnubg.weights", "$PSScriptRoot\LICENSE" $bin -Force
    if (-not $?) { Write-Error 'Copying to bin failed'; exit 1 }
    Remove-Item "$bin\FIBSMaster.old*.exe" -Force -ErrorAction SilentlyContinue   # those still running stay until next time
}

if (-not $NoTests) {
    & "$dir\bgtests.exe"
    if ($LASTEXITCODE) { Write-Error 'Tests FAILED'; exit 1 }
}
if ($Installer) {
    $iscc = @("$env:LOCALAPPDATA\Programs", ${env:ProgramFiles(x86)}, $env:ProgramFiles) |
            ForEach-Object { Join-Path $_ 'Inno Setup 6\ISCC.exe' } | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $iscc) { Write-Error 'Inno Setup 6 not found: https://jrsoftware.org/isinfo.php'; exit 1 }
    $version = [regex]::Match((Get-Content "$PSScriptRoot\src\version.h" -Raw), 'FIBSMASTER_VERSION "([^"]+)"').Groups[1].Value
    & $iscc /Qp "/DAppVersion=$version" "/DBuildDir=$dir" "$PSScriptRoot\installer\fibsmaster.iss"
    if ($LASTEXITCODE) { Write-Error 'The installer could not be made'; exit 1 }
    Write-Host "`nInstaller: $PSScriptRoot\dist\FIBSMaster-$version-setup.exe"
}
if ($NoInstall) { Write-Host "`nBuilt: $dir\FIBSMaster.exe (not installed)" }
else { Write-Host "`nBuilt: $bin\FIBSMaster.exe" }
