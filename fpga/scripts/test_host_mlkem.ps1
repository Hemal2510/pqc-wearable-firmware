param(
    [Parameter(Mandatory)][string]$WolfSsl,
    [Parameter(Mandatory)][string]$Corpus,
    [string]$Compiler = 'gcc.exe'
)

$project = (Resolve-Path "$PSScriptRoot/../..").Path
$wolf = (Resolve-Path $WolfSsl).Path
$out = (Resolve-Path $Corpus).Path
$patched = "$out/staged"
New-Item -ItemType Directory -Force "$patched/wolfcrypt/src" | Out-Null
Copy-Item -LiteralPath "$wolf/wolfcrypt/src/wc_mlkem.c" -Destination "$patched/wolfcrypt/src/wc_mlkem.c" -Force
& git -C $patched apply --no-index "$project/patches/wc_mlkem_public_cache.patch"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$flags = @('-std=c99','-include','stdio.h','-O2','-ffunction-sections','-fdata-sections',
    '-DWOLFCRYPT_ONLY','-DWOLFSSL_HAVE_MLKEM','-DWOLFSSL_WC_MLKEM','-DWOLFSSL_SHA3',
    '-DWOLFSSL_SHAKE128','-DWOLFSSL_SHAKE256','-DWC_NO_RNG','-DNO_FILESYSTEM',
    "-I$wolf","-I$project/app/include",'-Wl,--gc-sections')
foreach ($flavor in @('pinned','cache','matrix-fallback','full-fallback')) {
    $api = "$wolf/wolfcrypt/src/wc_mlkem.c"
    $extra = @()
    if ($flavor -ne 'pinned') {
        $api = "$patched/wolfcrypt/src/wc_mlkem.c"
        $extra = @('-DWEARABLE_MLKEM_PUBLIC_CACHE','-DWOLFSSL_MLKEM_CACHE_A')
    }
    if ($flavor -like '*-fallback') {
        $extra += '-DCONFIG_WEARABLE_FPGA_PACKED_PROTOCOL=1'
    }
    if ($flavor -eq 'matrix-fallback') {
        $extra += '-DCONFIG_WEARABLE_FPGA_MATRIX_BENCH=1'
    }
    if ($flavor -eq 'full-fallback') {
        $extra += '-DCONFIG_WEARABLE_FPGA_FULL_ENCAP=1'
    }
    & $Compiler @flags @extra "$project/fpga/tests/host_mlkem_acvp.c" $api `
        "$wolf/wolfcrypt/src/wc_mlkem_poly.c" "$wolf/wolfcrypt/src/sha3.c" `
        "$wolf/wolfcrypt/src/memory.c" -o "$out/$flavor.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Output "Checking $flavor ML-KEM"
    py -3 "$PSScriptRoot/host_mlkem_acvp.py" "$out/$flavor.exe" "$out/keyGen.json" "$out/encapDecap.json"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
