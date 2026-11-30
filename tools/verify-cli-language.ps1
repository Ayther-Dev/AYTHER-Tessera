#requires -Version 7
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$CliPath
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $CliPath)) {
    throw "CLI_LANG_CHECK_MISSING: $CliPath"
}

$hadTesseraLang = Test-Path Env:TESSERA_LANG
$savedTesseraLang = if ($hadTesseraLang) { $env:TESSERA_LANG } else { $null }

try {
    Remove-Item Env:TESSERA_LANG -ErrorAction SilentlyContinue

    # 1. Default language (en) without TESSERA_LANG
    $enOut = & $CliPath backend list | Out-String
    if ($LASTEXITCODE -ne 0) {
        throw "CLI_LANG_CHECK_1_FAILED: backend list exited with $LASTEXITCODE."
    }
    $enReport = $enOut | ConvertFrom-Json
    if ($enReport.schema_version -ne 2 -or
        $enReport.lang -cne 'en' -or
        $enReport.message_id -cne 'cli.completed') {
        throw "CLI_LANG_CHECK_1_INVALID: unexpected schema_version/lang/message_id."
    }
    $enBackends = @($enReport.backends | ForEach-Object { $_.id }) -join ','

    # 2. Explicit --lang es
    $esOut = & $CliPath backend list --lang es | Out-String
    if ($LASTEXITCODE -ne 0) {
        throw "CLI_LANG_CHECK_2_FAILED: backend list --lang es exited with $LASTEXITCODE."
    }
    $esReport = $esOut | ConvertFrom-Json
    if ($esReport.lang -cne 'es') {
        throw "CLI_LANG_CHECK_2_INVALID: expected lang=es, got $($esReport.lang)."
    }
    $esBackends = @($esReport.backends | ForEach-Object { $_.id }) -join ','
    if ($esBackends -cne $enBackends) {
        throw "CLI_LANG_CHECK_2_BACKENDS: expected [$enBackends], got [$esBackends]."
    }

    # 3. TESSERA_LANG=es with no arguments -> exit 2, cli.usage.general, lang=es
    $env:TESSERA_LANG = 'es'
    $errOut = & $CliPath 2>$null | Out-String
    if ($LASTEXITCODE -ne 2) {
        throw "CLI_LANG_CHECK_3_EXIT: expected exit 2, got $LASTEXITCODE."
    }
    $errReport = $errOut | ConvertFrom-Json
    if ($errReport.lang -cne 'es' -or
        $errReport.message_id -cne 'cli.usage.general') {
        throw "CLI_LANG_CHECK_3_INVALID: unexpected lang/message_id ($($errReport.lang)/$($errReport.message_id))."
    }

    Write-Host 'CLI language verified (en default, --lang es, TESSERA_LANG=es).'
    $global:LASTEXITCODE = 0
} finally {
    if ($hadTesseraLang) {
        $env:TESSERA_LANG = $savedTesseraLang
    } else {
        Remove-Item Env:TESSERA_LANG -ErrorAction SilentlyContinue
    }
}
