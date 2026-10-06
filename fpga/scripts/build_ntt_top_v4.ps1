# build_ntt_top_v4.ps1
# Builds the ntt_top bitstream (with the diagnostic RGB LED) for the OrangeCrab and can flash it.
# Prints which board pad each SPI signal is assigned to, so you can check your wiring.
#
# Run INSIDE the OSS CAD Suite window:
#   powershell -ExecutionPolicy Bypass -File .\build_ntt_top_v4.ps1 
# With the OrangeCrab in DFU mode, flash with:
#   powershell -ExecutionPolicy Bypass -File .\build_ntt_top_v4.ps1 -Flash
param(
    [string]$Root    = "D:\pqc-wearable-firmware\fpga",
    [string]$NewTop  = "",
    [string]$Device  = "--25k",
    [string]$Package = "CSFBGA285",
    [switch]$Flash
)

foreach ($tool in @('yosys', 'nextpnr-ecp5', 'ecppack', 'dfu-suffix', 'dfu-util')) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Write-Host "$tool not found. Run this inside the OSS CAD Suite window." -ForegroundColor Red
        exit 1
    }
}

$rtl     = Join-Path $Root "rtl"
$out     = Join-Path $Root "tests\orangecrab-ntt-top"
$lpf     = Join-Path $out "ntt_top.pcf"
$lpfDiag = Join-Path $out "ntt_top_diag.pcf"
$top     = Join-Path $rtl "top\ntt_top.v"
$json    = Join-Path $out "ntt_top.json"
$cfg     = Join-Path $out "ntt_top_out.config"
$bit     = Join-Path $out "ntt_top.bit"
$dfu     = Join-Path $out "ntt_top.dfu"

if ($NewTop -ne "") {
    Copy-Item $NewTop $top -Force
    Write-Host "Replaced $top" -ForegroundColor Green
}

if (-not (Test-Path $lpf)) {
    Write-Host "Constraints file not found: $lpf" -ForegroundColor Red
    exit 1
}

# ---- constraints: your file + RGB LED + pull resistors (all taken from the official OrangeCrab r0.2 pin list) ----
$content = @(Get-Content $lpf)
$content += @(
    'LOCATE COMP "rgb_led0_r" SITE "K4";',
    'IOBUF PORT "rgb_led0_r" IO_TYPE=LVCMOS33;',
    'LOCATE COMP "rgb_led0_g" SITE "M3";',
    'IOBUF PORT "rgb_led0_g" IO_TYPE=LVCMOS33;',
    'LOCATE COMP "rgb_led0_b" SITE "J3";',
    'IOBUF PORT "rgb_led0_b" IO_TYPE=LVCMOS33;',
    'LOCATE COMP "done_irq" SITE "C8";',
    'IOBUF PORT "done_irq" IO_TYPE=LVCMOS33;',
    'IOBUF PORT "sclk" PULLMODE=DOWN;',
    'IOBUF PORT "mosi" PULLMODE=DOWN;',
    'IOBUF PORT "cs_n" PULLMODE=UP;'
)
Set-Content -Path $lpfDiag -Value $content -Encoding ASCII

# ---- which board pad is each signal on? (names from the official OrangeCrab r0.2 pin list) ----
$names = @{
    'N17' = 'gpio_0  = the pad labelled 0'
    'M18' = 'gpio_1  = the pad labelled 1'
    'B10' = 'gpio_5  = the pad labelled 5'
    'B9'  = 'gpio_6  = the pad labelled 6'
    'C8'  = 'gpio_9  = the pad labelled 9'
    'B8'  = 'gpio_10 = the pad labelled 10'
    'A8'  = 'gpio_11 = the pad labelled 11'
    'H2'  = 'gpio_12 = the pad labelled 12'
    'J2'  = 'gpio_13 = the pad labelled 13'
    'L4'  = 'gpio_a0 = the pad labelled A0'
    'N3'  = 'gpio_a1 = the pad labelled A1'
    'N4'  = 'gpio_a2 = the pad labelled A2'
    'H4'  = 'gpio_a3 = the pad labelled A3'
    'V17' = 'rst_n   = the board reset line (active LOW, idles HIGH)'
    'J17' = 'usr_btn = the user button'
    'A9'  = 'clk48   = the 48 MHz oscillator'
}
Write-Host ""
Write-Host "Signal -> chip pin -> board pad (wire each nRF signal to this pad):" -ForegroundColor Cyan
foreach ($sig in @('sclk', 'cs_n', 'mosi', 'miso', 'rst', 'clk48')) {
    $m = Select-String -Path $lpf -Pattern ('LOCATE COMP "' + $sig + '" SITE "([A-Z0-9]+)"') | Select-Object -First 1
    if ($m) {
        $site = $m.Matches[0].Groups[1].Value
        $label = $names[$site]
        if (-not $label) { $label = "(not in my table)" }
        Write-Host ("  {0,-6} -> {1,-4} -> {2}" -f $sig, $site, $label)
    }
}
Write-Host "  done_irq -> C8 -> gpio_9 = the pad labelled 9 (new in v4, optional: wire it to an nRF GPIO later)"
Write-Host ""

# ---- 1/4 synthesis ----
$incFile = Get-ChildItem $rtl -Recurse -Filter params.vh | Select-Object -First 1
if (-not $incFile) { $incFile = Get-ChildItem $Root -Recurse -Filter params.vh | Select-Object -First 1 }
if (-not $incFile) { Write-Host "params.vh not found under $Root" -ForegroundColor Red; exit 1 }
$inc = $incFile.DirectoryName.Replace('\', '/')

$lines = @()
foreach ($f in (Get-ChildItem $rtl -Recurse -Filter *.v)) {
    $lines += "read_verilog -I$inc " + $f.FullName.Replace('\', '/')
}
$lines += "synth_ecp5 -top ntt_top -json " + $json.Replace('\', '/')

$ys = Join-Path $out "build_ntt_top.ys"
Set-Content -Path $ys -Value $lines -Encoding ASCII

Write-Host "1/4 synthesis (yosys)..." -ForegroundColor Cyan
yosys -q -l (Join-Path $out "yosys.log") -s $ys
if ($LASTEXITCODE -ne 0) {
    Write-Host "yosys failed. Last lines of $out\yosys.log:" -ForegroundColor Red
    Get-Content (Join-Path $out "yosys.log") -Tail 15
    exit 1
}

# ---- 2/4 place and route ----
Write-Host "2/4 place and route (nextpnr-ecp5)..." -ForegroundColor Cyan
nextpnr-ecp5 $Device --package $Package --json $json --lpf $lpfDiag --lpf-allow-unconstrained --textcfg $cfg
if ($LASTEXITCODE -ne 0) { Write-Host "nextpnr failed." -ForegroundColor Red; exit 1 }

# ---- 3/4 bitstream ----
Write-Host "3/4 bitstream (ecppack)..." -ForegroundColor Cyan
ecppack --compress --freq 38.8 --input $cfg --bit $bit
if ($LASTEXITCODE -ne 0) { Write-Host "ecppack failed." -ForegroundColor Red; exit 1 }

# ---- 4/4 DFU file ----
Copy-Item $bit $dfu -Force
dfu-suffix -v 1209 -p 5af0 -a $dfu
if ($LASTEXITCODE -ne 0) { Write-Host "dfu-suffix failed." -ForegroundColor Red; exit 1 }

Write-Host ""
Write-Host "Built: $dfu" -ForegroundColor Green

if ($Flash) {
    Write-Host "Flashing (the OrangeCrab must be in DFU mode)..." -ForegroundColor Cyan
    dfu-util -d 1209:5af0 -a 0 -D $dfu
    if ($LASTEXITCODE -ne 0) {
        Write-Host "dfu-util could not talk to the board. Put it in DFU mode and run again with -Flash." -ForegroundColor Red
        exit 1
    }
    Write-Host "Flashed. Unplug the OrangeCrab and plug it in again (without holding the button)." -ForegroundColor Green
}
else {
    Write-Host "To flash: put the OrangeCrab in DFU mode, then run this script again with -Flash"
}
