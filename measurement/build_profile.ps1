param(
    [Parameter(Mandatory)]
    [ValidateSet('original','previous','control','primitive','resident-kem','resident-dsa',
                 'resident-both','kem-library','thumb2','cpu128','speed','lto-control','lto','idle','sensor','ble',
                 'contact','integrated')]
    [string]$Profile,
    [ValidateSet(2,20)]
    [int]$ReportSeconds = 2,
    [ValidateRange(0,17)]
    [int]$Operation = 3,
    [ValidateRange(1,10000)]
    [int]$Iterations = 100,
    [ValidateRange(0,1000)]
    [int]$Warmup = 0,
    [ValidateRange(1,60000)]
    [int]$IdleMs = 100,
    [switch]$Diagnostic,
    [string[]]$ExtraFragment = @()
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$base = Join-Path $repo 'build/research-matrix'
$source = Join-Path $repo 'app'
$variant = @{
    control = @(); primitive = @(); 'resident-kem' = @('resident-mlkem.conf')
    'resident-dsa' = @('resident-mldsa.conf'); 'resident-both' = @('resident-mlkem.conf','resident-mldsa.conf')
    'kem-library' = @('mlkem-library-cache.conf')
    thumb2 = @('crypto-thumb2.conf'); cpu128 = @('crypto-128mhz.conf')
    speed = @('crypto-speed.conf'); 'lto-control' = @('crypto-lto-control.conf')
    lto = @('crypto-lto-control.conf','crypto-lto.conf')
    idle = @('idle.conf'); sensor = @('sensor-only.conf'); ble = @('ble-only.conf')
    contact = @('sensor-only.conf','sensor-contact.conf','sensor-irq.conf')
    integrated = @('sensor-contact.conf','sensor-irq.conf','ble-completion.conf','ble-2m.conf',
                   'resident-mlkem.conf','resident-mldsa.conf')
}
$isolated = $Profile -in @('primitive','resident-kem','resident-dsa','resident-both','kem-library','thumb2','cpu128','speed','lto-control','lto')
$controllerFree = $isolated
$reference = $null
$firmwareCommit = git -C $repo rev-parse HEAD
git -C $repo diff --quiet HEAD --
$trackedDirty = $LASTEXITCODE -ne 0
$fragments = @('measurement.conf','low-power.conf')
$arguments = @()
New-Item -ItemType Directory -Path $base -Force | Out-Null
if ($Profile -in @('original','previous')) {
    if ($Diagnostic) { throw 'Use diagnostic mode with isolated primitive profiles.' }
    $reference = if ($Profile -eq 'original') { 'ea52d66' } else { 'power-optimization-pre-implementation' }
    if ($Profile -eq 'original' -and $ReportSeconds -ne 2) { throw 'The original build has a fixed report cadence.' }
    $archive = Join-Path $base "$Profile.tar"
    $export = Join-Path $base "$Profile-source"
    New-Item -ItemType Directory -Path $export -Force | Out-Null
    git -C $repo archive --format=tar "--output=$archive" $reference
    if ($LASTEXITCODE -ne 0) { throw "Failed to export $reference" }
    tar -xf $archive -C $export
    if ($LASTEXITCODE -ne 0) { throw "Failed to extract $reference" }
    $source = Join-Path $export 'app'
    # Original CMake resolves wolfSSL as a sibling and uses a normal variable.
    $dependencyLink = Join-Path $export 'wolfssl'
    $dependency = Join-Path $repo 'wolfssl'
    if (-not (Test-Path $dependencyLink)) {
        New-Item -ItemType Junction -Path $dependencyLink -Target $dependency | Out-Null
    }
    $link = Get-Item -LiteralPath $dependencyLink
    if ($link.LinkType -ne 'Junction' -or $link.Target -ne $dependency) {
        throw "Unexpected wolfSSL source at $dependencyLink"
    }
    if ($Profile -eq 'original') { $fragments = @('measurement.conf') }
} else {
    $fragments += $variant[$Profile]
}
if ($isolated) {
    $name = "$Profile-op$Operation-n$Iterations-w$Warmup-idle$IdleMs"
    $fragments += 'crypto-isolated.conf'
    if ($Diagnostic) {
        $name += '-diagnostic'
        $fragments += 'crypto-diagnostic.conf'
    }
    $settings = Join-Path $base "$name.conf"
    @("CONFIG_WEARABLE_BENCH_OPERATION=$Operation",
      "CONFIG_WEARABLE_BENCH_ITERATIONS=$Iterations",
      "CONFIG_WEARABLE_BENCH_WARMUP=$Warmup",
      "CONFIG_WEARABLE_BENCH_IDLE_MS=$IdleMs") | Set-Content -Encoding ascii $settings
    $fragments += $settings.Replace('\','/')
} else {
    if ($Diagnostic) { throw 'Use diagnostic mode with isolated primitive profiles.' }
    $name = "$Profile-${ReportSeconds}s"
    if ($Profile -ne 'original' -and $ReportSeconds -eq 2) { $fragments += 'benchmark.conf' }
}
if ($ExtraFragment.Count -gt 0) {
    $fragments += $ExtraFragment
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $digest = $sha.ComputeHash([Text.Encoding]::UTF8.GetBytes(($ExtraFragment -join ';')))
        $suffix = [BitConverter]::ToString($digest,0,4).Replace('-','')
    } finally {
        $sha.Dispose()
    }
    $name += "-$suffix"
}
$build = Join-Path $base $name
$extra = $fragments -join ';'
$wolfssl = (Join-Path $repo 'wolfssl').Replace('\','/')
if ($controllerFree) {
    $arguments += @('--no-sysbuild', '--', "-DEXTRA_CONF_FILE=$extra", "-DWOLFSSL_DIR=$wolfssl")
} else {
    $arguments += @('--sysbuild', '--', "-Dapp_EXTRA_CONF_FILE=$extra", "-Dapp_WOLFSSL_DIR=$wolfssl")
    if ($Profile -ne 'original') {
        $network = (Join-Path $source 'net-low-power.conf').Replace('\','/')
        $arguments += "-Dhci_ipc_EXTRA_CONF_FILE=$network"
    }
}
$arguments += '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'
try {
    # Windows PowerShell maps redirected native stderr to ErrorRecords.
    $ErrorActionPreference = 'Continue'
    west build -b nrf5340dk/nrf5340/cpuapp $source -d $build @arguments
    $buildStatus = $LASTEXITCODE
} finally {
    $ErrorActionPreference = 'Stop'
}
if ($buildStatus -ne 0) { throw "Firmware build failed: $build" }
if ($reference) {
    $firmwareCommit = git -C $repo rev-parse $reference
    $trackedDirty = $false
}
if ($Profile -eq 'lto' -and -not (Select-String -Quiet -Path (Join-Path $build 'zephyr/.config') -Pattern '^CONFIG_LTO=y$')) {
    throw 'LTO was requested but is absent from the generated configuration.'
}
@{ firmware_commit = $firmwareCommit; profile = $Profile; fragments = $fragments;
   report_seconds = $ReportSeconds; operation = $Operation; controller_free = $controllerFree;
   diagnostic = [bool]$Diagnostic; tracked_source_dirty = $trackedDirty } | ConvertTo-Json | Set-Content -Encoding ascii (Join-Path $build 'profile.json')
Write-Output "Build directory: $build"
