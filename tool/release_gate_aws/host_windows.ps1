# The gate's work on a Windows x64 EC2 host (Windows Server 2025), started by gate.sh through SSM:
#   host_windows.ps1 -Run <run> -Sha <sha> -HostName <host> -Bucket <bucket> [-BucketRegion <region>]
# Installs the toolchain once (Python, Git for Windows, VS 2022 Build Tools with a Windows 11 SDK, the SDK's debuggers),
# waits for the source tree the linux-x64 host packs after its gclient sync (runs/<run>/windows-x64/src.tar: the same
# commit and dependencies), builds natively with tool\raya_build_win_x64.ps1 bootstrapped by the windows-x64 SDK zip named
# in runs/<run>/bootstrap-windows-x64, packages the candidate zip, then runs its assigned segments with segment.sh under
# Git Bash. Same S3 layout as host.sh.
param([Parameter(Mandatory)][string]$Run, [Parameter(Mandatory)][string]$Sha, [Parameter(Mandatory)][string]$HostName,
      [Parameter(Mandatory)][string]$Bucket, [string]$BucketRegion = 'us-east-2')
$ErrorActionPreference = 'Continue'; $ProgressPreference = 'SilentlyContinue'
$B = $Bucket; $Rg = $BucketRegion; $R = "runs/$Run/windows-x64"; $W = 'C:\rg'
New-Item -ItemType Directory -Force $W, "$W\dl", "$W\logs" | Out-Null
$HostLog = "$W\host-$HostName.log"
function Log([string]$m) { $l = "$(Get-Date -Format u) $m"; Add-Content $HostLog $l; $l }
function Put([string]$key, [string]$text) { Write-S3Object -BucketName $B -Key $key -Content $text -Region $Rg | Out-Null }
function PutFile([string]$key, [string]$file) { Write-S3Object -BucketName $B -Key $key -File $file -Region $Rg | Out-Null }
function SyncLog { try { PutFile "$R/host/$HostName.log" $HostLog } catch {} }
# The SDK folder in a build output or an unzipped release: raya-sdk (dart-sdk in older builds)
function SdkIn([string]$dir) { foreach ($n in 'raya-sdk', 'dart-sdk') { if (Test-Path "$dir\$n") { return "$dir\$n" } }; return "$dir\raya-sdk" }
function RefreshPath { $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User') }

# 1. toolchain (once per host)
Set-MpPreference -DisableRealtimeMonitoring $true -ErrorAction SilentlyContinue
Add-MpPreference -ExclusionPath $W -ErrorAction SilentlyContinue
New-ItemProperty -Path 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem' -Name LongPathsEnabled -Value 1 -PropertyType DWORD -Force | Out-Null
if (-not (Test-Path "$W\setup.done")) {
  Log 'toolchain setup'
  Invoke-WebRequest 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-amd64.exe' -OutFile "$W\dl\python.exe"
  Start-Process "$W\dl\python.exe" -ArgumentList '/quiet InstallAllUsers=1 PrependPath=1 Include_test=0' -Wait
  Invoke-WebRequest 'https://github.com/git-for-windows/git/releases/download/v2.51.2.windows.1/Git-2.51.2-64-bit.exe' -OutFile "$W\dl\git.exe"
  Start-Process "$W\dl\git.exe" -ArgumentList '/VERYSILENT /NORESTART /NOCANCEL /SP- /COMPONENTS="gitlfs,assoc,windowsterminal"' -Wait
  Invoke-WebRequest 'https://aka.ms/vs/17/release/vs_buildtools.exe' -OutFile "$W\dl\vs_buildtools.exe"
  Start-Process "$W\dl\vs_buildtools.exe" -ArgumentList '--quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --includeRecommended' -Wait
  Invoke-WebRequest 'https://go.microsoft.com/fwlink/?linkid=2286561' -OutFile "$W\dl\winsdksetup.exe"
  Start-Process "$W\dl\winsdksetup.exe" -ArgumentList '/features OptionId.WindowsDesktopDebuggers /quiet /norestart' -Wait
  RefreshPath
  git config --system core.longpaths true
  git config --global --add safe.directory '*'
  Set-Content "$W\setup.done" (Get-Date -Format u)
  Log "toolchain: $(python --version 2>&1); $(git --version)"
}
RefreshPath
# an interrupted setup can leave Python out: install it again until it is there
for ($k = 0; $k -lt 3 -and -not (Get-Command python -ErrorAction SilentlyContinue); $k++) {
  Log 'python missing: installing'
  if (-not (Test-Path "$W\dl\python.exe")) { Invoke-WebRequest 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-amd64.exe' -OutFile "$W\dl\python.exe" }
  Start-Process "$W\dl\python.exe" -ArgumentList '/quiet InstallAllUsers=1 PrependPath=1 Include_test=0' -Wait
  RefreshPath
}
# python3: the tests and tool scripts call python3 (as on macOS and Linux); python.org's installer provides python.exe only
$pyExe = (Get-Command python -ErrorAction SilentlyContinue | Where-Object { $_.Source -notlike '*WindowsApps*' } | Select-Object -First 1).Source
if ($pyExe -and -not (Test-Path (Join-Path (Split-Path $pyExe) 'python3.exe'))) { Copy-Item $pyExe (Join-Path (Split-Path $pyExe) 'python3.exe') }
# Node for the web guards (dart2js / dart2wasm output runs on node)
if (-not (Test-Path "$W\node\node.exe")) {
  Invoke-WebRequest 'https://nodejs.org/dist/v22.21.1/node-v22.21.1-win-x64.zip' -OutFile "$W\dl\node.zip"
  Expand-Archive "$W\dl\node.zip" -DestinationPath "$W\dl\node" -Force
  Move-Item "$W\dl\node\node-v22.21.1-win-x64" "$W\node"
}
$env:Path = "$W\node;$env:Path"
# A temp folder without backslashes: Git Bash scripts pass TEMP paths through echo/printf, where \r and \t escape
New-Item -ItemType Directory -Force "$W\tmp" | Out-Null
$env:TMP = "$W\tmp"; $env:TEMP = "$W\tmp"; $env:TMPDIR = 'C:/rg/tmp'
$bash = 'C:\Program Files\Git\bin\bash.exe'

# 2. source tree from the linux-x64 host, bootstrap SDK
$t0 = Get-Date
Put "$R/build/status" "WAITING-FOR-SOURCE $(Get-Date -Format u)"
$srcKey = "$R/src.tar"
while (-not (Get-S3Object -BucketName $B -Key $srcKey -Region $Rg)) {
  $lx = try { (Read-S3Object -BucketName $B -Key "runs/$Run/linux-x64/build/status" -File "$W\lxstatus.txt" -Region $Rg | Out-Null); Get-Content "$W\lxstatus.txt" } catch { '' }
  if ("$lx" -like 'FAIL*') { Log 'linux-x64 build failed: no source tree'; Put "$R/build/status" 'FAIL no source tree (linux-x64 failed)'; SyncLog; exit 1 }
  Start-Sleep 30
}
Log 'source tree ready'
Remove-Item -Recurse -Force "$W\src" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$W\src" | Out-Null
Read-S3Object -BucketName $B -Key $srcKey -File "$W\dl\src.tar" -Region $Rg | Out-Null
tar -xf "$W\dl\src.tar" -C "$W\src" 2>&1 | Select-Object -Last 5
Remove-Item "$W\dl\src.tar"
$sdkRoot = "$W\src\sdk"
# The Linux host's ninja and gn (no .exe) would shadow the Windows ones when GN's toolchain runs `ninja -t msvc`
foreach ($f in "$sdkRoot\buildtools\ninja\ninja", "$sdkRoot\buildtools\gn") { Remove-Item -Force $f -ErrorAction SilentlyContinue }
Read-S3Object -BucketName $B -Key "runs/$Run/bootstrap-windows-x64" -File "$W\bootname.txt" -Region $Rg | Out-Null
$bz = (Get-Content "$W\bootname.txt" | Select-Object -First 1).Trim()
Read-S3Object -BucketName $B -Key "inputs/$bz" -File "$W\dl\boot.zip" -Region $Rg | Out-Null
Remove-Item -Recurse -Force "$W\boot" -ErrorAction SilentlyContinue
Expand-Archive "$W\dl\boot.zip" -DestinationPath "$W\boot" -Force
New-Item -ItemType Directory -Force "$sdkRoot\tools\sdks" | Out-Null
# the build's bootstrap location, under either name
foreach ($n in 'dart-sdk', 'raya-sdk') {
  Remove-Item -Recurse -Force "$sdkRoot\tools\sdks\$n" -ErrorAction SilentlyContinue
  Copy-Item -Recurse (SdkIn "$W\boot") "$sdkRoot\tools\sdks\$n"
}
# a release SDK (raya-sdk layout) as the bootstrap also gets the build's names (bin\dart.exe, ...)
& python "$sdkRoot\tool\raya_package_sdk.py" --restore-build-names "$sdkRoot\tools\sdks\dart-sdk"
Log "checkout: $(git -C $sdkRoot log --oneline -1); bootstrap $bz"

# 3. native build
Put "$R/build/status" "RUNNING $(Get-Date -Format u)"
$tb = Get-Date
powershell -ExecutionPolicy Bypass -File "$sdkRoot\tool\raya_build_win_x64.ps1" ddc_stable_test raya_runtime *> "$W\build.log"
$rc = $LASTEXITCODE
Log "build exit $rc in $([int]((Get-Date) - $tb).TotalMinutes) min"
PutFile "$R/build/build.log" "$W\build.log"
if ($rc -ne 0) { Put "$R/build/status" "FAIL build rc=$rc $(Get-Date -Format u)"; SyncLog; exit 1 }
$out = "$sdkRoot\out\ReleaseX64"
$outSdk = SdkIn $out; $sdkName = Split-Path $outSdk -Leaf
$verLine = (& "$outSdk\bin\raya.exe" --version 2>&1 | Select-Object -First 1)
$ver = if ("$verLine" -match '^Raya (\S+) ') { $Matches[1] } else { 'unknown' }
$zip = "raya-$ver-windows-x64.zip"
Remove-Item -Recurse -Force "$W\stage", "$W\candidate" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$W\stage", "$W\candidate" | Out-Null
$dll = Get-ChildItem $out -Filter raya_runtime.dll -ErrorAction SilentlyContinue | Select-Object -First 1
# the release layout: raya-sdk\ with bin\raya.exe, rayavm.exe, rayaaotruntime.exe (tool\raya_package_sdk.py)
$pkgArgs = @("$sdkRoot\tool\raya_package_sdk.py", $outSdk, "$W\stage")
if ($dll) { $pkgArgs += @('--runtime-lib', $dll.FullName) }
& python @pkgArgs
if ($LASTEXITCODE -ne 0) { Put "$R/build/status" "FAIL package $(Get-Date -Format u)"; SyncLog; exit 1 }
# bsdtar (C:\Windows\System32\tar.exe) writes forward-slash entry names; Compress-Archive in Windows PowerShell 5.1
# writes backslashes, which unzip -Z1 and other tools read as one file name (raya-sdk\bin\raya.exe)
& "$env:SystemRoot\System32\tar.exe" -a -c -f "$W\candidate\$zip" -C "$W\stage" raya-sdk
if ($LASTEXITCODE -ne 0) { Put "$R/build/status" "FAIL zip $(Get-Date -Format u)"; SyncLog; exit 1 }
$h = (Get-FileHash "$W\candidate\$zip").Hash.ToLower()
Set-Content "$W\candidate\SHA256SUMS" "$h  $zip"
Set-Content "$W\candidate\MANIFEST.txt" @("zip: $zip", "version: $verLine", "source: riptide-compute/raya $Sha",
  'build: native EC2 Windows build (tool\raya_build_win_x64.ps1 ddc_stable_test raya_runtime) of the linux-x64 host''s synced tree',
  "bootstrap: $bz", "sha256: $h", "runtime dll: $(if ($dll) { $dll.Name } else { 'none' })")
foreach ($f in Get-ChildItem "$W\candidate") { PutFile "$R/build/candidate/$($f.Name)" $f.FullName }
Put "$R/build/status" "OK $([int]((Get-Date) - $t0).TotalSeconds) s $(Get-Date -Format u) $ver"
Log "BUILD-OK $ver"
SyncLog
Remove-Item -Recurse -Force "$W\candsdk" -ErrorAction SilentlyContinue
Expand-Archive "$W\candidate\$zip" -DestinationPath "$W\candsdk" -Force

# 4. segments
Read-S3Object -BucketName $B -Key "$R/assign/$HostName" -File "$W\assign.txt" -Region $Rg | Out-Null
$env:RAYA_EXPECT_VERSION = try { Read-S3Object -BucketName $B -Key "runs/$Run/expect-version" -File "$W\expect.txt" -Region $Rg | Out-Null; (Get-Content "$W\expect.txt" | Select-Object -First 1).Trim() } catch { '' }
$segScript = ("$W\scripts\segment.sh" -replace '\\', '/')
foreach ($seg in Get-Content "$W\assign.txt") {
  if (-not $seg.Trim()) { continue }
  $n = $seg -replace '[ /]', '_'
  $L = "$W\logs\$n"
  Remove-Item -Recurse -Force $L -ErrorAction SilentlyContinue
  New-Item -ItemType Directory -Force $L | Out-Null
  Put "$R/seg/$n/status" "RUNNING $(Get-Date -Format u) $HostName"
  $ts = Get-Date
  $env:RAYA_CI_LOGS = ($L -replace '\\', '/'); $env:RAYA_CANDIDATE_SDK = ((SdkIn "$W\candsdk") -replace '\\', '/')
  $env:RAYA_CI_RESULTS = "$($env:RAYA_CI_LOGS)/results.tsv"
  Push-Location $sdkRoot
  & $bash -lc "cd '$($sdkRoot -replace '\\', '/')' && bash '$segScript' $seg" *> "$L\segment.out"
  $rc = $LASTEXITCODE
  Pop-Location
  $dt = [int]((Get-Date) - $ts).TotalSeconds
  if (-not (Test-Path "$L\results.tsv") -or -not (Get-Content "$L\results.tsv")) {
    $t = ((Get-Content "$L\segment.out" -Tail 8) -join ' ') -replace "`t", ' '
    Set-Content "$L\results.tsv" "FAIL`t$seg`tno result (rc $rc): $t"
  }
  Compress-Archive -Path $L -DestinationPath "$W\logs\$n.zip" -Force
  PutFile "$R/seg/$n/results.tsv" "$L\results.tsv"; PutFile "$R/seg/$n/logs.zip" "$W\logs\$n.zip"
  Put "$R/seg/$n/status" "DONE rc=$rc ${dt}s $(Get-Date -Format u) $HostName"
  Log "$seg rc=$rc ${dt}s"
  Remove-Item "$W\logs\$n.zip"
  SyncLog
}
Log "RUN-DONE $HostName"
SyncLog
