#requires -Version 7
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$ZipPath
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $ZipPath)) {
    throw "RELEASE_ZIP_MISSING: $ZipPath"
}

$hadTesseraLang = Test-Path Env:TESSERA_LANG
$savedTesseraLang = if ($hadTesseraLang) { $env:TESSERA_LANG } else { $null }
Remove-Item Env:TESSERA_LANG -ErrorAction SilentlyContinue

$tempDir = Join-Path ([IO.Path]::GetTempPath()) ("tessera-rel-check-" + [Guid]::NewGuid().ToString('N'))
try {
    Expand-Archive -LiteralPath $ZipPath -DestinationPath $tempDir -Force
    $cli = Get-ChildItem -Path $tempDir -Filter 'tessera.exe' -Recurse | Select-Object -First 1
    if (-not $cli) {
        throw "RELEASE_CLI_MISSING: tessera.exe not found in $ZipPath."
    }
    $json = & $cli.FullName backend list | Out-String
    if ($LASTEXITCODE -ne 0) {
        throw "RELEASE_CLI_FAILED: tessera backend list exited with $LASTEXITCODE."
    }
    $report = $json | ConvertFrom-Json
    $actual = @($report.backends | ForEach-Object { $_.id })
    $expected = @('megadrive', 'megacd', 'pico', 'synthetic.minimal', 'synthetic.complete')
    if (($actual -join ',') -cne ($expected -join ',')) {
        throw "RELEASE_BACKENDS_MISMATCH: expected [$($expected -join ', ')], got [$($actual -join ', ')]."
    }
    & "$PSScriptRoot/verify-cli-language.ps1" -CliPath $cli.FullName
    Write-Host "Release ZIP verified: $($actual -join ', ')."
} finally {
    if ($hadTesseraLang) {
        $env:TESSERA_LANG = $savedTesseraLang
    } else {
        Remove-Item Env:TESSERA_LANG -ErrorAction SilentlyContinue
    }
    if (Test-Path -LiteralPath $tempDir) {
        Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}
