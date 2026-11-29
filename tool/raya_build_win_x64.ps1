# Builds the Raya SDK on Windows x64 (release), natively, into out\ReleaseX64\dart-sdk (bin\raya.exe), and prints it.
#
# Needs, once per machine:
#   - Visual Studio 2022 Build Tools with "Desktop development with C++" and a Windows 11 SDK, e.g.
#       vs_buildtools.exe --quiet --wait --add Microsoft.VisualStudio.Workload.VCTools
#         --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --includeRecommended
#   - the Windows SDK's "Debugging Tools for Windows" (gn gen copies dbghelp.dll from Windows Kits\10\Debuggers), e.g.
#       winsdksetup.exe /features OptionId.WindowsDesktopDebuggers /quiet /norestart
#     (winsdksetup.exe: https://go.microsoft.com/fwlink/?linkid=2286561, the Windows SDK 10.0.26100 installer)
#   - Python 3 on PATH as python.exe (python.org installer, "Add python.exe to PATH")
#   - Git on PATH (the version string carries the commit)
# and in the checkout:
#   - the dependencies a Mac or Linux checkout has (third_party, .dart_tool/package_config.json, ...)
#   - a Windows Raya SDK at tools\sdks\dart-sdk (the bootstrap): a released windows-x64 SDK, or one cross-built on a
#     Mac with `tool/raya_build_win_x64_on_mac.sh -j8 create_sdk`
# This script fetches the Windows clang, gn and ninja (the CIPD packages and versions DEPS pins) when they are missing.
#
# Usage: powershell -ExecutionPolicy Bypass -File tool\raya_build_win_x64.ps1 [extra tools/build.ray arguments]
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root

$bootstrap = "$root\tools\sdks\dart-sdk\bin\raya.exe"
if (-not (Test-Path $bootstrap)) { throw "no bootstrap Raya SDK at tools\sdks\dart-sdk (see the header)" }

# Windows buildtools from CIPD, at the versions DEPS pins.
$deps = Get-Content "$root\DEPS" -Raw
function Pin([string]$name) {
  if ($deps -notmatch "`"$name`": `"([^`"]+)`"") { throw "DEPS has no $name" }
  $Matches[1]
}
$packages = @(
  @{ dir = 'win-x64\clang'; check = 'win-x64\clang\bin\clang-cl.exe'; package = 'fuchsia/third_party/clang/windows-amd64'; version = Pin 'clang_version' },
  @{ dir = 'win'; check = 'win\gn.exe'; package = 'gn/gn/windows-amd64'; version = Pin 'gn_version' },
  @{ dir = 'ninja'; check = 'ninja\ninja.exe'; package = 'infra/3pp/tools/ninja/windows-amd64'; version = Pin 'ninja_tag' }
)
$missing = $packages | Where-Object { -not (Test-Path "$root\buildtools\$($_.check)") }
if ($missing) {
  $cipd = "$root\buildtools\.cipd_client\cipd.exe"
  if (-not (Test-Path $cipd)) {
    New-Item -ItemType Directory -Force (Split-Path $cipd) | Out-Null
    Invoke-WebRequest 'https://chrome-infra-packages.appspot.com/client?platform=windows-amd64&version=latest' -OutFile $cipd
  }
  $ensure = ($missing | ForEach-Object { "@Subdir $($_.dir -replace '\\', '/')`n$($_.package) $($_.version)" }) -join "`n"
  $ensureFile = "$root\buildtools\.cipd_client\ensure.txt"
  Set-Content -Path $ensureFile -Value $ensure
  & $cipd ensure -root "$root\buildtools" -ensure-file $ensureFile -log-level warning
  if ($LASTEXITCODE -ne 0) { throw "cipd ensure failed ($LASTEXITCODE)" }
}

# The installed Visual Studio (not depot_tools' packaged toolchain). Build Tools install under Program Files (x86),
# where build/vs_toolchain.py doesn't look for 2022 on its own.
$env:DEPOT_TOOLS_WIN_TOOLCHAIN = '0'
if (-not $env:vs2022_install) {
  $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
  if (Test-Path $vswhere) {
    $env:vs2022_install = & $vswhere -version '[17.0,18.0)' -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath
  }
  if (-not $env:vs2022_install) { throw 'no Visual Studio 2022 with the C++ tools (see the header)' }
}
$env:GYP_MSVS_OVERRIDE_PATH = $env:vs2022_install

& $bootstrap tools/build.ray --mode release --arch x64 create_sdk runtime @args
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$sdk = "$root\out\ReleaseX64\dart-sdk"
"Raya SDK: $sdk"
& "$sdk\bin\raya.exe" --version
