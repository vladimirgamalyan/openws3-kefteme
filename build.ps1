# One-command build in Docker (nothing is installed on Windows): the firmware (build/fw.bin), the installer page with it
# (build/openws3.html), the host tests, the charge logic on the 8051 simulator (make simtest, about a minute), and the pictures of the
# custom screens (docs/screens_custom).
#   .\build.ps1              build + tests + simulator + screens
#   .\build.ps1 -PdVariant   also the experimental USB-C PD boot variant (issue #3, README.md) into build-pd/
#   .\build.ps1 -ColorTest   also the colour-test firmware (a display test, no charging; README.md) into build-colortest/
#   .\build.ps1 -FontTest    also the font-test firmware (a display test, no charging; README.md) into build-fonttest/
#   .\build.ps1 -Clean       start from an empty build/
param([switch]$PdVariant, [switch]$ColorTest, [switch]$FontTest, [switch]$Clean)
$ErrorActionPreference = 'Stop'
$image = 'whoopstor-fw-build:sdcc-4.6.0'
$root = $PSScriptRoot

Get-Content -Raw (Join-Path $root 'Dockerfile') | docker build -q -t $image - | Out-Null
if ($LASTEXITCODE) { throw 'docker build failed' }

$steps = @()
if ($Clean) { $steps += 'make clean' }
$steps += 'make', 'make test', 'make simtest', 'make screens-custom'
if ($PdVariant) { $steps += 'make BUILD=build-pd EXTRA_CFLAGS="-DBYPASS_SETTLE=1 -DUSB_LATE=1" all' }
if ($ColorTest) { $steps += 'make BUILD=build-colortest EXTRA_CFLAGS="-DCOLOR_TEST=1" all' }
if ($FontTest) { $steps += 'make BUILD=build-fonttest EXTRA_CFLAGS="-DFONT_TEST=1" all' }
docker run --rm -v "${root}:/src" -w /src $image sh -c ($steps -join ' && ')
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
Write-Host "OK: build/fw.bin, build/openws3.html$(if ($PdVariant) { ', build-pd/openws3.html' })$(if ($ColorTest) { ', build-colortest/openws3.html' })$(if ($FontTest) { ', build-fonttest/openws3.html' })"
