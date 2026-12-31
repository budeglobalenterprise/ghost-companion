# Run in an existing ESP-IDF 5.5 PowerShell. No flashing, installation or erasure.
$ErrorActionPreference = "Stop"
if (-not $env:IDF_PATH) { throw "Open your ESP-IDF PowerShell first." }
$previousTarget = $env:IDF_TARGET
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    if (Test-Path merge.py) {
        python merge.py
        if ($LASTEXITCODE) { throw "Voice merge failed." }
    } elseif (-not (Test-Path voices/pack.bin)) {
        Write-Warning "No voice pack found (device/voices/pack.bin). Building without recorded voices; the voice partition will not be flashed."
    }
    Set-Location firmware
    idf.py --version
    if ($LASTEXITCODE) { throw "ESP-IDF unavailable." }
    if (Test-Path sdkconfig) {
        if (-not (Select-String -Path sdkconfig -Pattern '^CONFIG_IDF_TARGET="esp32s3"$' -Quiet)) {
            throw "Existing sdkconfig targets another board. Use a fresh extraction."
        }
    }
    $env:IDF_TARGET = "esp32s3"
    idf.py build
    if ($LASTEXITCODE) { throw "Build failed. Inspect the first compiler error." }
    idf.py size
    if ($LASTEXITCODE) { throw "Size report failed." }
    $app = Get-Item -LiteralPath 'build/ghost_companion.bin'
    if ($app.Length -gt 0x400000) { throw "Factory partition exceeded." }
    Write-Output "Build passed. Review partition layout and board backup before any flash."
} finally {
    $env:IDF_TARGET = $previousTarget
    Pop-Location
}
