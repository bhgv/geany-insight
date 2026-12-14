# SPDX-License-Identifier: GPL-2.0-or-later
#requires -Version 5.1
# EN: Provision Windows tools, prepare portable bundles and build the editor.
# RU: Устанавливает инструменты Windows, готовит переносимые наборы и собирает редактор.
[CmdletBinding()]
param(
    [string]$RootDir = '',
    [string]$MsysRoot = '',
    [string]$CacheDir = '',
    [string]$DownloadBundle = '',
    [string]$UseBundle = '',
    [ValidatePattern('^(?:auto|https://[A-Za-z0-9.-]+(?::[0-9]+)?(?:/[A-Za-z0-9._~-]+)*/?)$')]
    [string]$MsysMirror = 'auto',
    [switch]$MsysSkipTlsVerify,
    [ValidateSet('Internal', 'System', 'Disabled')][string]$ClangProvider = 'Internal',
    [switch]$Autotools,
    [switch]$Packaging,
    [switch]$FetchSources,
    [string]$SourceDir = '',
    [string]$InstallDir = '',
    [switch]$NonInteractive,
    [switch]$BuildEditor,
    [ValidateRange(0, 2147483647)][int]$Jobs = 0,
    [switch]$UseCheckout,
    [switch]$Plan,
    [switch]$Help
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 progress rendering can severely slow binary downloads.
$ProgressPreference = 'SilentlyContinue'
$manifestPath = Join-Path $PSScriptRoot 'windows-toolchain.json'
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($Help) {
    @'
Geany Insight Windows x64 toolchain bootstrap
  .\setup-windows.ps1 [-MsysRoot C:\msys64] [-ClangProvider Internal|System|Disabled]
    [-FetchSources] [-SourceDir C:\src\geany-insight] [-Autotools] [-Packaging]
    [-RootDir D:\Development\Insight] [-InstallDir PATH] [-CacheDir PATH]
    [-MsysMirror auto|HTTPS-URL] [-MsysSkipTlsVerify]
    [-DownloadBundle PATH | -UseBundle PATH]
    [-BuildEditor] [-Jobs 0|N] [-UseCheckout] [-NonInteractive] [-Plan] [-Help]
From a repository checkout: build.cmd -BuildEditor
-UseCheckout defaults SourceDir to the checkout containing this script.
Default: show the location chooser, then install/update MSYS2 UCRT64 and Meson build tools for internal Clang.
-FetchSources also clones the editor and initializes the version engine and internal LLVM sources.
-Jobs defaults to 0 (automatic); pass a positive value to set the build job limit.
-BuildEditor builds Icarus Verilog from pinned sources and logs output under RootDir\logs.
-DownloadBundle PATH prepares all editor sources and tools for transfer, without compiling.
-UseBundle PATH restores that bundle and builds without network downloads.
Occupied tool/source folders are preserved; bundle-specific sibling folders are used.
The source snapshot inside the bundle is built, not the checkout hosting this launcher.
Use the same ClangProvider/Autotools/Packaging options for preparation and offline use.
-Plan prints the download/package plan without changing anything.
Close other MSYS2 processes before running. Existing MSYS2 receives a full update.
No Visual Studio, WSL, global PATH or machine execution-policy changes are needed.
'@ | Write-Output
    return
}
if ($DownloadBundle -and $UseBundle) { throw 'Use either -DownloadBundle or -UseBundle.' }
if ($DownloadBundle -or $UseBundle) { $BuildEditor = $true }
if (-not $RootDir) {
    $RootDir = Join-Path $env:LOCALAPPDATA 'GeanyInsight'
    if ($RootDir -notmatch '^[A-Za-z]:\\[A-Za-z0-9_\\.\-]+$') { $RootDir = Join-Path $env:SystemDrive 'Development\GeanyInsight' }
}
if (-not $MsysRoot) {
    $toolsDirectory = if ($DownloadBundle) { 'tools\bundle-msys64' } else { 'tools\msys64' }
    $MsysRoot = Join-Path $RootDir $toolsDirectory
}
if (-not $SourceDir -and $UseBundle) { $SourceDir = Join-Path $RootDir 'offline-source' }
if (-not $SourceDir) {
    $SourceDir = if ($UseCheckout) { [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')) } else { Join-Path $RootDir 'src' }
}
if (-not $InstallDir) { $InstallDir = Join-Path $RootDir 'editor' }
$defaultCache = -not $CacheDir
if ($defaultCache) { $CacheDir = Join-Path $RootDir 'downloads' }
if ($BuildEditor) { $FetchSources = $true }
$packages = @($manifest.packages.common)
if ($Autotools) { $packages += @($manifest.packages.autotools) }
if ($BuildEditor) { $packages += @($manifest.packages.simulator) }
$packages = @($packages | Select-Object -Unique)
if ($Packaging) { $packages += @($manifest.packages.packaging) }
if ($ClangProvider -eq 'System') { $packages += @($manifest.packages.systemClang) }
if ($Plan) {
    [ordered]@{ msysRoot=$MsysRoot; msysMirror=$MsysMirror; installer=$manifest.installer; packages=$packages;
        downloadBundle=$DownloadBundle; useBundle=$UseBundle; clangProvider=$ClangProvider; simulator=$(if ($BuildEditor) { $manifest.iverilog }); jobs=$Jobs; fetchSources=[bool]$FetchSources; sourceDir=$SourceDir; rootDir=$RootDir; installDir=$InstallDir; cacheDir=$CacheDir; buildEditor=[bool]$BuildEditor; nonInteractive=[bool]$NonInteractive } |
        ConvertTo-Json -Depth 6
    return
}
if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT -or
    -not [Environment]::Is64BitOperatingSystem) { throw 'Windows x64 is required.' }
$locationHelper = Join-Path $PSScriptRoot 'select-windows-folders.ps1'
. $locationHelper
$locations = @{RootDir=$RootDir; MsysRoot=$MsysRoot; SourceDir=$SourceDir; InstallDir=$InstallDir}
if (-not $NonInteractive) {
    $settingsKey = 'HKCU:\Software\GeanyInsight'
    if (-not $PSBoundParameters.ContainsKey('RootDir')) {
        try {
            $saved = Get-ItemPropertyValue -LiteralPath $settingsKey -Name BuildLocations -ErrorAction Stop |
                ConvertFrom-Json
            $remembered = @{}
            foreach ($name in $locations.Keys) { $remembered[$name] = $saved.$name }
            $remembered = Test-InsightLocations $remembered
            foreach ($name in $remembered.Keys) {
                if (-not $PSBoundParameters.ContainsKey($name) -and -not $UseBundle) { $locations[$name] = $remembered[$name] }
            }
        } catch {
            Write-Verbose 'No usable saved build locations.'
        }
    }
    $locations = Select-InsightLocations $locations
    try {
        if (-not (Test-Path -LiteralPath $settingsKey)) {
            $null = New-Item -Path $settingsKey -ErrorAction Stop
        }
        Set-ItemProperty -LiteralPath $settingsKey -Name BuildLocations -Value ($locations | ConvertTo-Json -Compress) -ErrorAction Stop
    } catch {
        Write-Warning 'Could not save the selected build locations.'
    }
}
$locations = Test-InsightLocations $locations
$RootDir=$locations.RootDir; $MsysRoot=$locations.MsysRoot
$SourceDir=$locations.SourceDir; $InstallDir=$locations.InstallDir
if ($defaultCache) { $CacheDir=Join-Path $RootDir 'downloads' }
if ($DownloadBundle -and -not $PSBoundParameters.ContainsKey('MsysRoot')) {
    $MsysRoot = Join-Path $RootDir (Join-Path 'tools' 'bundle-msys64')
}
# Keep installation paths compatible with the MSYS2 installer and shell launchers.
if ($MsysRoot -notmatch '^[A-Za-z]:\\[A-Za-z0-9_\\.\-]+$') {
    throw 'MsysRoot must be an absolute drive path without spaces, e.g. C:\msys64.'
}
$MsysRoot = [IO.Path]::GetFullPath($MsysRoot).TrimEnd('\')
$bash = Join-Path $MsysRoot 'usr\bin\bash.exe'
$envNames = @('INSIGHT_OFFLINE','GIT_ALLOW_PROTOCOL','INSIGHT_BUNDLE_PATH','INSIGHT_MSYS_SKIP_TLS_VERIFY','MSYSTEM','CHERE_INVOKING','INSIGHT_BOOTSTRAP_MIRROR','INSIGHT_BOOTSTRAP_PACKAGES','INSIGHT_BOOTSTRAP_SOURCE','INSIGHT_BOOTSTRAP_FETCH','INSIGHT_BOOTSTRAP_INTERNAL','INSIGHT_BOOTSTRAP_INSTALL','INSIGHT_BOOTSTRAP_PROVIDER','INSIGHT_BOOTSTRAP_JOBS','INSIGHT_BOOTSTRAP_BUILD_LOG','INSIGHT_BOOTSTRAP_CACHE','INSIGHT_BOOTSTRAP_BASH')
$previous = @{}
foreach ($name in $envNames) { $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
# EN: Bound automatic concurrency using CpuJobs and currently AvailableBytes; reserve 1 GiB and budget 4 GiB per job, capped at two.
# RU: Ограничивает параллельность по CpuJobs и свободным AvailableBytes; резервирует 1 ГиБ и 4 ГиБ на задачу, максимум две.
function Get-InsightAutomaticJobs([int]$CpuJobs, [long]$AvailableBytes) {
    $budget = [Math]::Max([long]0, [long]($AvailableBytes - 1GB))
    $memoryJobs = [Math]::Max(1, [Math]::Floor($budget / 4GB))
    return [int][Math]::Max(1, [Math]::Min(2, [Math]::Min($CpuJobs, $memoryJobs)))
}
function Wait-InsightProcess([Diagnostics.Process]$Child, [string]$Stage) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while (-not $Child.WaitForExit(20000)) {
        Write-Host ('[Running] {0} - elapsed {1:hh\:mm\:ss}' -f $Stage, $clock.Elapsed)
    }
    $code = $Child.ExitCode
    if ($null -eq $code) { throw "${Stage}: Windows did not report a process exit code." }
    return $code
}

function Invoke-Msys([string]$Script, [string]$Stage, [switch]$AllowCoreRestart) {
    # A UTF-8/LF file avoids native argument quoting and CRLF stdin differences
    # between Windows PowerShell 5.1 and PowerShell 7.
    $scriptFile = [IO.Path]::GetTempFileName()
    try {
        [IO.File]::WriteAllText($scriptFile, ($Script.Replace("`r", '') + "`n"), (New-Object Text.UTF8Encoding($false)))
        $scriptArg = '"' + ($scriptFile -replace '\\','/') + '"'
        $start = New-Object Diagnostics.ProcessStartInfo
        $start.FileName = $bash
        $start.Arguments = '--login ' + $scriptArg
        $start.UseShellExecute = $false
        $child = [Diagnostics.Process]::Start($start)
        try { $code = Wait-InsightProcess $child $Stage } finally { $child.Dispose() }
    } finally {
        Remove-Item -LiteralPath $scriptFile -Force
    }
    if ($code -ne 0 -and -not $AllowCoreRestart) { throw "${Stage}: MSYS2 exited with code $code. See the output above." }
    if ($code -ne 0) { Write-Host "[Resume] $Stage exited with code $code; continuing in a fresh MSYS2 shell." }
    return $code
}
# EN: Run the pacman Script for Stage, allowing a shell restart on the core update.
# RU: Выполняет Script для этапа Stage с возможностью перезапуска оболочки при обновлении ядра.
function Invoke-InsightPacman([string]$Script, [string]$Stage, [switch]$AllowCoreRestart) {
    # Give each attempt its own server; keep signature and repository policies.
    $prefix = @'
set -e
config=$(mktemp)
trap 'rm -f "$config"' EXIT
awk -v base="$INSIGHT_BOOTSTRAP_MIRROR" -v skip_tls="$INSIGHT_MSYS_SKIP_TLS_VERIFY" '
    /^[[:space:]]*\[/ {
        options = $0 ~ /^[[:space:]]*\[options\][[:space:]]*$/
        standard = $0 ~ /^[[:space:]]*\[(msys|mingw32|mingw64|ucrt64|clang64|clangarm64|clang32)\][[:space:]]*$/
        print
        if (options && skip_tls == "1")
            print "XferCommand = /usr/bin/curl --disable --insecure --fail --location --proto =https,http --proto-redir =https,http --output %o %u"
        if (standard) {
            if ($0 ~ /\[msys\]/) print "Server = " base "/msys/$arch/"
            else print "Server = " base "/mingw/$repo/"
        }
        next
    }
    options && skip_tls == "1" && /^[[:space:]]*XferCommand[[:space:]]*=/ { next }
    standard && /^[[:space:]]*Server[[:space:]]*=/ { next }
    standard && /^[[:space:]]*Include[[:space:]]*=.*\/mirrorlist\.(msys|mingw)[[:space:]]*$/ { next }
    { print }
' /etc/pacman.conf > "$config"
if [ "$INSIGHT_MSYS_SKIP_TLS_VERIFY" = 1 ] && [ ! -x /usr/bin/curl ]; then
    echo "MSYS2 curl is required for -MsysSkipTlsVerify." >&2
    exit 1
fi
pacman() { command pacman --config "$config" "$@"; }
'@
    $env:INSIGHT_MSYS_SKIP_TLS_VERIFY = if ($MsysSkipTlsVerify) { '1' } else { '0' }
    if ($MsysSkipTlsVerify) {
        Write-Warning "$Stage downloads will skip HTTPS certificate verification. Pacman signature policy is unchanged."
    }
    $limit = if ($AllowCoreRestart) { 1 } else { 3 }
    $preferred = $env:INSIGHT_BOOTSTRAP_MIRROR
    $candidates = @($preferred)
    if ($MsysMirror -eq 'auto') {
        foreach ($candidate in @('https://repo.msys2.org', 'https://mirror.yandex.ru/mirrors/msys2', 'https://mirrors.dotsrc.org/msys2')) {
            if ($candidates -notcontains $candidate) { $candidates += $candidate }
        }
    }
    for ($attempt = 1; $attempt -le $limit; $attempt++) {
        $mirror = $candidates[($attempt - 1) % $candidates.Count]
        $env:INSIGHT_BOOTSTRAP_MIRROR = $mirror
        $label = $mirror
        Write-Host "[Mirror] $Stage ($attempt/$limit): $label"
        try {
            $null = Invoke-Msys ($prefix + [char]10 + $Script) -Stage $Stage -AllowCoreRestart:$AllowCoreRestart
            return
        } catch {
            if ($attempt -eq $limit) {
                throw "$($_.Exception.Message) Check the MSYS2 mirror, or rerun with -MsysMirror <HTTPS base URL>."
            }
            Write-Host "[Retry] $($_.Exception.Message) Retrying $Stage ($($attempt + 1)/$limit) in 5 seconds."
            Start-Sleep -Seconds 5
        }
    }
}
function Receive-InsightInstaller([string]$Url, [string]$Destination) {
    $response = $null
    $inputStream = $null
    $outputStream = $null
    try {
        $request = [Net.WebRequest]::Create($Url)
        $request.Timeout = 60000
        $request.ReadWriteTimeout = 60000
        $response = $request.GetResponse()
        $length = $response.ContentLength
        $inputStream = $response.GetResponseStream()
        $outputStream = [IO.File]::Create($Destination)
        $buffer = New-Object byte[] 65536
        $received = 0L
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $nextReport = 0L
        while (($count = $inputStream.Read($buffer, 0, $buffer.Length)) -gt 0) {
            $outputStream.Write($buffer, 0, $count)
            $received += $count
            if ($clock.ElapsedMilliseconds -ge $nextReport) {
                if ($length -gt 0) {
                    $percent = [Math]::Min(99, [Math]::Floor(100.0 * $received / $length))
                    Write-Host ('  {0}% ({1:N1}/{2:N1} MiB)' -f $percent, ($received / 1MB), ($length / 1MB))
                } else {
                    Write-Host ('  {0:N1} MiB received' -f ($received / 1MB))
                }
                $nextReport = $clock.ElapsedMilliseconds + 1000
            }
        }
        if ($length -ge 0 -and $received -ne $length) { throw "Incomplete installer download: $received of $length bytes." }
        $completion = if ($length -gt 0) { '100% downloaded' } else { 'Download complete' }
        Write-Host ('  {0}: {1:N1} MiB. Verifying SHA256...' -f $completion, ($received / 1MB))
    } finally {
        if ($outputStream) { $outputStream.Dispose() }
        if ($inputStream) { $inputStream.Dispose() }
        if ($response) { $response.Dispose() }
    }
}
. (Join-Path $PSScriptRoot 'windows-offline.ps1')
if ($DownloadBundle) { Test-InsightBundleLocation ([IO.Path]::GetFullPath($DownloadBundle)) }
if ($UseBundle) { Test-InsightBundleLocation ([IO.Path]::GetFullPath($UseBundle)) }
try {
    if ($UseBundle) {
        Restore-InsightBundle ([IO.Path]::GetFullPath($UseBundle))
    }
    if (-not $UseBundle) {
        if (-not (Test-Path -LiteralPath $bash)) {
            if ((Test-Path -LiteralPath $MsysRoot) -and @(Get-ChildItem -LiteralPath $MsysRoot -Force).Count) {
                throw 'MSYS2 directory is nonempty but has no bash.exe; choose a new MsysRoot.'
            }
            New-Item -ItemType Directory -Path $CacheDir -Force | Out-Null
            $installer = Join-Path $CacheDir $manifest.installer.file
            [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
            if (-not (Test-Path -LiteralPath $installer)) {
                $partial = "$installer.partial"
                Write-Host "[Download] $($manifest.installer.file) from $($manifest.installer.url)"
                try {
                    for ($attempt = 1; $attempt -le 3; $attempt++) {
                        try {
                            Receive-InsightInstaller $manifest.installer.url $partial
                            break
                        } catch {
                            if ($attempt -eq 3) { throw }
                            if (Test-Path -LiteralPath $partial) {
                                Remove-Item -LiteralPath $partial -Force
                            }
                            $retryDelay = 5 * $attempt
                            Write-Warning "Installer download attempt $attempt failed. Retrying in $retryDelay seconds. $($_.Exception.Message)"
                            Start-Sleep -Seconds $retryDelay
                        }
                    }
                    Move-Item -LiteralPath $partial -Destination $installer -Force
                } finally {
                    if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial -Force }
                }
            } else {
                Write-Host "[Cache] Verifying $installer"
            }
            $hash = (Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash.ToLowerInvariant()
            if ($hash -ne $manifest.installer.sha256) { throw "Installer SHA256 mismatch. Remove $installer and retry." }
            Write-Host '[Install] MSYS2 (the installer reports its own progress)...'
            $process = Start-Process -FilePath $installer -ArgumentList @('in','--confirm-command','--accept-messages','--root',($MsysRoot -replace '\\','/')) -PassThru
            $code = Wait-InsightProcess $process 'MSYS2 installer'
            if ($code -ne 0) { throw "MSYS2 installer failed ($code)." }
            if (-not (Test-Path -LiteralPath $bash)) { throw 'Installer did not create usr\bin\bash.exe.' }
        }
        $env:MSYSTEM = 'UCRT64'
        $env:CHERE_INVOKING = '1'
        $env:INSIGHT_BOOTSTRAP_MIRROR = if ($MsysMirror -eq 'auto') { 'https://repo.msys2.org' } else { $MsysMirror.TrimEnd('/') }
        $env:INSIGHT_BOOTSTRAP_PACKAGES = $packages -join ' '
        # Core updates may terminate their shell; always resume in a new login shell.
        # Only this first exit is tolerated; the second full upgrade must succeed.
        Write-Host '[Update] MSYS2 (close all other MSYS2 terminals first)...'
        Invoke-InsightPacman 'pacman -Syu --noconfirm' -Stage 'MSYS2 core update' -AllowCoreRestart
        Invoke-InsightPacman 'set -e; pacman -Syu --noconfirm' -Stage 'MSYS2 full update'
        Write-Host '[Packages] Downloading and installing UCRT64 build tools...'
        Invoke-InsightPacman -Stage 'UCRT64 packages' -Script @'
set -euo pipefail
read -r -a packages <<< "$INSIGHT_BOOTSTRAP_PACKAGES"
pacman -S --needed --noconfirm "${packages[@]}"
for tool in gcc g++ pkg-config meson ninja cmake python3 git; do
    command -v "$tool"
done
pkg-config --atleast-version=3.22 gtk+-3.0
pkg-config --atleast-version=2.56 glib-2.0
gcc --version | head -n 1
meson --version
cmake --version
pacman -Q "${packages[@]}"
'@
        if ($FetchSources) {
            Write-Host "[Sources] Geany Insight and compiler sources: $SourceDir"
            $env:INSIGHT_BOOTSTRAP_SOURCE = [IO.Path]::GetFullPath($SourceDir)
            $env:INSIGHT_BOOTSTRAP_FETCH = $manifest.repository
            $env:INSIGHT_BOOTSTRAP_INTERNAL = if ($ClangProvider -eq 'Internal') { '1' } else { '0' }
            $null = Invoke-Msys -Stage 'Git source checkout' -Script @'
set -euo pipefail
source_dir=$(cygpath -u "$INSIGHT_BOOTSTRAP_SOURCE")
github_repo_key() {
    local url=${1,,}
    local pattern='^(https://github\.com/|ssh://git@github\.com/|git@github\.com:)([a-z0-9-]+/[a-z0-9._-]+)/?$'
    [[ $url =~ $pattern ]] || return 1
    printf '%s\n' "${BASH_REMATCH[2]%.git}"
}
if [ -e "$source_dir/.git" ]; then
    origin=$(git -C "$source_dir" config --local --get remote.origin.url || true)
    if [ "$origin" != "$INSIGHT_BOOTSTRAP_FETCH" ]; then
        if ! origin_key=$(github_repo_key "$origin") ||
           ! expected_key=$(github_repo_key "$INSIGHT_BOOTSTRAP_FETCH") ||
           [ "$origin_key" != "$expected_key" ]; then
            printf 'Expected origin for this checkout: %s. Select a checkout of that repository or an empty source directory.\n' "$INSIGHT_BOOTSTRAP_FETCH" >&2
            exit 1
        fi
    fi
else
    git clone --progress --depth 1 "$INSIGHT_BOOTSTRAP_FETCH" "$source_dir"
fi
if [ "$INSIGHT_BOOTSTRAP_INTERNAL" = 1 ] && [ ! -f "$source_dir/external/llvm-project/llvm/CMakeLists.txt" ]; then
    printf '%s\n' '[Sources] Downloading internal LLVM/Clang'
    git -C "$source_dir" submodule update --progress --init --depth 1 -- external/llvm-project
fi
if [ ! -f "$source_dir/external/libgit2/CMakeLists.txt" ]; then
    printf '%s\n' '[Sources] Downloading embedded version engine'
    git -C "$source_dir" submodule update --progress --init --depth 1 -- external/libgit2
fi
# Never pull/reset an existing checkout or overwrite initialized sources.
git -C "$source_dir" rev-parse HEAD
'@
        }
    }
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    if ($DownloadBundle) {
        Save-InsightBundle ([IO.Path]::GetFullPath($DownloadBundle))
        return
    }
    if ($BuildEditor) {
        if ($Jobs -eq 0) {
            $cpuJobs = [Environment]::ProcessorCount
            try {
                $available = (Get-CimInstance -ClassName Win32_OperatingSystem -ErrorAction Stop).FreePhysicalMemory * 1KB
                $Jobs = Get-InsightAutomaticJobs $cpuJobs $available
            } catch {
                $Jobs = 1
            }
        }
        $env:INSIGHT_BOOTSTRAP_JOBS = [string]$Jobs
        Write-Host "[Build] Parallel jobs: $Jobs"
        Write-Host "[Build] Clang provider: $ClangProvider; building slang and Geany Insight for $InstallDir"
        $env:INSIGHT_BOOTSTRAP_INSTALL=$InstallDir
        $env:INSIGHT_BOOTSTRAP_PROVIDER=$ClangProvider.ToLowerInvariant()
        $env:INSIGHT_BOOTSTRAP_CACHE = [IO.Path]::GetFullPath($CacheDir)
        # Keep native Python on MSYS2 bash when Windows also supplies a WSL launcher.
        # Указываем Python оболочку MSYS2, если в Windows есть и программа запуска WSL.
        $env:INSIGHT_BOOTSTRAP_BASH = [IO.Path]::GetFullPath($bash)
        $logDirectory = Join-Path $RootDir 'logs'
        New-Item -ItemType Directory -Path $logDirectory -Force | Out-Null
        $buildLog = Join-Path $logDirectory ('build-{0:yyyyMMdd-HHmmssfff}-{1}.log' -f (Get-Date), $PID)
        $env:INSIGHT_BOOTSTRAP_BUILD_LOG = [IO.Path]::GetFullPath($buildLog)
        Write-Host "[Build log] $buildLog"
        try {
            $null = Invoke-Msys -Stage 'Clang, slang and editor build' -Script @'
set -u
log_file=$(cygpath -u "$INSIGHT_BOOTSTRAP_BUILD_LOG") || exit 1
(
set -euo pipefail
cd "$(cygpath -u "$INSIGHT_BOOTSTRAP_SOURCE")"
printf '[Source revision] %s\n' "$(git rev-parse HEAD)"
if [ "${INSIGHT_OFFLINE:-0}" = 1 ]; then
    python3 insight/tools/windows_bundle.py validate --cache "$INSIGHT_BOOTSTRAP_CACHE" --provider "$INSIGHT_BOOTSTRAP_PROVIDER"
fi
export CC=gcc CXX=g++
export NINJA_STATUS='[ %f/%t %p ] '
install_dir=$(cygpath -m "$INSIGHT_BOOTSTRAP_INSTALL")
python3 insight/tools/build_editor.py --backend meson --jobs "$INSIGHT_BOOTSTRAP_JOBS" --clang-provider "$INSIGHT_BOOTSTRAP_PROVIDER" --prefix "$install_dir" --download-cache "$(cygpath -m "$INSIGHT_BOOTSTRAP_CACHE")" --install -- --libdir=lib -Dhtml-docs=disabled -Dpdf-docs=disabled -Dapi-docs=disabled -Dgtkdoc=false -Dvte=false -Dmac-integration=disabled
python3 insight/tools/bundle_windows_dependencies.py --installed-editor --package "$install_dir" --sdk "$(cygpath -m /ucrt64)"
) 2>&1 | tee -- "$log_file"
statuses=("${PIPESTATUS[@]}")
if (( statuses[0] != 0 )); then
    exit "${statuses[0]}"
fi
exit "${statuses[1]}"
'@
        } catch {
            if (Test-Path -LiteralPath $buildLog) {
                $firstFailure = Select-String -LiteralPath $buildLog -Pattern '^\s*FAILED:' | Select-Object -First 1
                # EN: Skip GCC/Clang source excerpts. They can contain strings that look like errors.
                # RU: Пропускаем строки исходника из GCC/Clang, в которых может быть текст, похожий на ошибку.
                $sourceExcerpt = '^\s*(?:\d+\s*)?\|'
                $buildErrorPattern = '\berror:(?!:)|undefined reference|cannot find -l|out of memory|cannot allocate memory|Killed signal terminated program'
                $firstError = Get-Content -LiteralPath $buildLog | ForEach-Object { $_ -replace '\x1b\[[0-9;]*[mK]', '' } |
                    Where-Object { $_ -notmatch $sourceExcerpt -and $_ -match $buildErrorPattern } |
                    Select-Object -First 1
                if ($firstFailure) { Write-Host "[First failed command] $($firstFailure.Line.Trim())" }
                if ($firstError) { Write-Host "[First build error] $($firstError.Trim())" }
                if ($firstError -and $firstError -match 'out of memory|cannot allocate memory|Killed signal terminated program') {
                    Write-Host '[Recovery] Rerun the same build command with -Jobs 1. Keep the build directory to reuse completed objects.'
                }
                # EN: Include the underlying install exception, not just Meson's generic OSError summary.
                # RU: Показываем исходное исключение установки, а не только общее сообщение OSError от Meson.
                $installError = Select-String -LiteralPath $buildLog -Pattern '(?:PermissionError:|FileNotFoundError:|OSError:|\[WinError \d+\]|\[Errno \d+\]|Font installation failed:)' |
                    Select-Object -First 1
                if ($installError) { Write-Host "[Install diagnostic] $($installError.Line.Trim())" }
            }
            throw "Build failed. Build log: $buildLog. $($_.Exception.Message)"
        }
    }
    Write-Host "Editor sources: $SourceDir"
    Write-Host "Editor installation: $InstallDir"
    Write-Host "Ready. Open $MsysRoot\ucrt64.exe and follow windows-build.md (EN/RU)."
    if (-not $BuildEditor) { Write-Host 'Tools ready; use -BuildEditor to compile and install the editor, Clang and slang.' }
} finally {
    foreach ($name in $envNames) { [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process') }
}
