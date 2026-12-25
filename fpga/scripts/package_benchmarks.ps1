param(
    [Parameter(Mandatory)][string]$Evidence,
    [Parameter(Mandatory)][string]$MatrixRoute,
    [string]$FullRoute,
    [switch]$AppendFull,
    [string]$DfuSuffix = 'dfu-suffix.exe'
)

$evidenceRoot = (Resolve-Path -LiteralPath $Evidence).Path
$matrix = (Resolve-Path -LiteralPath $MatrixRoute).Path
$package = "$evidenceRoot/flash"
$project = (Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
$ErrorActionPreference = 'Stop'

function Copy-Mcu($profile, $destination) {
    Copy-Item -LiteralPath "$evidenceRoot/$profile/merged.hex",
        "$evidenceRoot/$profile/merged_CPUNET.hex" -Destination $destination
    Copy-Item -LiteralPath "$evidenceRoot/$profile/app/zephyr/.config" -Destination "$destination/app.config"
    Copy-Item -LiteralPath "$evidenceRoot/$profile/app/zephyr/zephyr.dts" -Destination "$destination/zephyr.dts"
    Copy-Item -LiteralPath "$evidenceRoot/$profile-build.log", "$evidenceRoot/$profile-configure.log" -Destination $destination
}

function Copy-Fpga($route, $destination) {
    $timing = Get-Content -LiteralPath "$route/timing.json" -Raw | ConvertFrom-Json
    $constrained = @($timing.fmax.PSObject.Properties | Where-Object { $_.Value.constraint -eq 24 })
    if ($constrained.Count -ne 1 -or $constrained[0].Value.achieved -lt 24) {
        throw "The $route image has not passed the 24 MHz fabric constraint."
    }
    Copy-Item -LiteralPath "$route/ntt_top.bit", "$route/ntt_top.lpf", "$route/timing.json",
        "$route/tools.json", "$route/nextpnr.log", "$route/yosys.log" -Destination $destination
    Copy-Item -LiteralPath "$route/ntt_top.bit" -Destination "$destination/orangecrab.dfu"
    & $DfuSuffix -v 1209 -p 5af0 -a "$destination/orangecrab.dfu"
    if ($LASTEXITCODE -ne 0) { throw "Could not add the OrangeCrab DFU suffix" }
}

if ($AppendFull -and (!$FullRoute -or !(Test-Path -LiteralPath "$package/SHA256SUMS.txt"))) {
    throw "Appending B5 requires an existing flash package and the qualified full route."
}
if ($AppendFull -and (Test-Path -LiteralPath "$package/B5")) {
    throw "The flash package already contains B5."
}
if (!$AppendFull -and (Test-Path -LiteralPath $package)) {
    throw "The flash package already exists. Use a fresh evidence package directory."
}
foreach ($profile in @('B0','B1-size','B1-speed','B2','B3','B4') | Where-Object { !$AppendFull }) {
    New-Item -ItemType Directory -Force "$package/$profile" | Out-Null
    if ($profile -eq 'B0') {
        Copy-Item -LiteralPath "$evidenceRoot/B0/mcu-exp7-4mhz-async.hex" -Destination "$package/B0/merged.hex"
        Copy-Item -LiteralPath "$evidenceRoot/B0/merged_CPUNET.hex" -Destination "$package/B0"
        Copy-Item -LiteralPath "$evidenceRoot/B0/ntt_top_cs11_24mhz.dfu" -Destination "$package/B0/orangecrab.dfu"
        Copy-Item -LiteralPath "$evidenceRoot/B0/ntt_top.bit", "$evidenceRoot/B0/timing.json",
            "$evidenceRoot/B0/nextpnr.log", "$evidenceRoot/B0/zephyr.dts",
            "$evidenceRoot/B0/fpga-exp7-4mhz-async.conf" -Destination "$package/B0"
        Copy-Item -LiteralPath "$evidenceRoot/B0/.config" -Destination "$package/B0/app.config"
    } else {
        Copy-Mcu $profile "$package/$profile"
    }
}
foreach ($file in @('orangecrab.dfu','ntt_top.bit','timing.json','nextpnr.log') | Where-Object { !$AppendFull }) {
    Copy-Item -LiteralPath "$package/B0/$file" -Destination "$package/B2"
}
foreach ($profile in @('B3','B4') | Where-Object { !$AppendFull }) {
    Copy-Fpga $matrix "$package/$profile"
}
if ($FullRoute) {
    $full = (Resolve-Path -LiteralPath $FullRoute).Path
    New-Item -ItemType Directory -Force "$package/B5" | Out-Null
    Copy-Mcu 'B5' "$package/B5"
    Copy-Fpga $full "$package/B5"
}

Copy-Item -LiteralPath "$project/docs/fpga-resident-protocol.md", "$project/docs/fpga-resident-benchmark.md",
    "$project/docs/fpga-resident-implementation.md" -Destination $package
Get-ChildItem -LiteralPath $package -File -Recurse | Where-Object { $_.FullName -ne "$package/SHA256SUMS.txt".Replace('/','\') } | Sort-Object FullName | ForEach-Object {
    $relative = $_.FullName.Substring($package.Length + 1).Replace('\','/')
    "{0}  {1}" -f (Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant(), $relative
} | Set-Content -Encoding ascii "$package/SHA256SUMS.txt"
