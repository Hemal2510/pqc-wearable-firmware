param(
    [Parameter(Mandatory)][ValidateSet('B1-size','B1-speed','B2','B3','B4','B5')][string]$Profile,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$WolfSsl,
    [string]$Toolchain = 'C:/ncs/toolchains/b620d30767',
    [string]$Zephyr = 'C:/ncs/v2.9.3/zephyr'
)

$sourceRoot = (Resolve-Path "$PSScriptRoot/../..").Path.Replace('\', '/')
$env:PATH = "$Toolchain;$Toolchain/mingw64/bin;$Toolchain/bin;$Toolchain/opt/bin;$Toolchain/opt/bin/Scripts;$Toolchain/opt/nanopb/generator-bin;$Toolchain/opt/zephyr-sdk/arm-zephyr-eabi/bin;$env:PATH"
$env:PYTHONPATH = "$Toolchain/opt/bin;$Toolchain/opt/bin/Lib;$Toolchain/opt/bin/Lib/site-packages"
$env:ZEPHYR_TOOLCHAIN_VARIANT = 'zephyr'
$env:ZEPHYR_SDK_INSTALL_DIR = "$Toolchain/opt/zephyr-sdk"
$env:WOLFSSL_DIR = (Resolve-Path $WolfSsl).Path.Replace('\', '/')
$env:ZEPHYR_BASE = $Zephyr

$fragments = switch ($Profile) {
    'B1-size' { "$sourceRoot/app/fpga-b1-cache.conf" }
    'B1-speed' { "$sourceRoot/app/fpga-b1-cache.conf;$sourceRoot/app/fpga-b1-speed.conf" }
    'B2' { "$sourceRoot/app/fpga-b2-bridge.conf" }
    'B3' { "$sourceRoot/app/fpga-b1-cache.conf;$sourceRoot/app/fpga-b1-speed.conf;$sourceRoot/app/fpga-b3-matrix.conf" }
    'B4' { "$sourceRoot/app/fpga-b1-cache.conf;$sourceRoot/app/fpga-b1-speed.conf;$sourceRoot/app/fpga-b3-matrix.conf;$sourceRoot/app/fpga-b4-resident.conf" }
    'B5' { "$sourceRoot/app/fpga-b1-cache.conf;$sourceRoot/app/fpga-b1-speed.conf;$sourceRoot/app/fpga-b3-matrix.conf;$sourceRoot/app/fpga-b4-resident.conf;$sourceRoot/app/fpga-b5-full.conf" }
}

New-Item -ItemType Directory -Force $OutputRoot | Out-Null
$out = (Resolve-Path $OutputRoot).Path.Replace('\', '/')
$build = "$out/$Profile"
$cmake = "$Toolchain/opt/bin/cmake.exe"
$ErrorActionPreference = 'Continue'
& $cmake -S "$Zephyr/share/sysbuild" -B $build -G Ninja '-DBOARD=nrf5340dk/nrf5340/cpuapp' `
    "-DAPP_DIR=$sourceRoot/app" "-Dapp_EXTRA_CONF_FILE=$fragments" *> "$out/$Profile-configure.log"
if ($LASTEXITCODE -ne 0) {
    Get-Content "$out/$Profile-configure.log" -Tail 24
    exit $LASTEXITCODE
}

& $cmake --build $build --parallel 4 *> "$out/$Profile-build.log"
$buildStatus = $LASTEXITCODE
Get-Content "$out/$Profile-build.log" -Tail 16
exit $buildStatus
