#requires -Version 7
<#
.SYNOPSIS
Installs the pinned LLVM archive for clang-cl into a dedicated tool directory
and prepends its bin directory to PATH / GITHUB_PATH.

.DESCRIPTION
The windows-2025-vs2026 image moves MSVC and LLVM independently. Image
20261116 ships MSVC 14.52, whose STL refuses Clang older than 22
(STL1000), next to LLVM 20, so a job that lands on it cannot compile any
C++ with the presets. Installing the official LLVM archive into a dedicated
directory avoids mixing files with the preinstalled Program Files\LLVM
and allows caching the toolchain cleanly across runs.
#>
[CmdletBinding()]
param(
    [string]$Version = '22.1.8',
    [string]$Sha256 = 'd96c2cc1736f4eb7fa43cb9bbdf56d93551a9ae0a9aadb9c99c3c3b2b712a234',
    [string]$InstallRoot = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not $IsWindows) { throw 'install_pinned_llvm.ps1 only runs on Windows.' }

if (-not $InstallRoot) {
    if ($env:RUNNER_TOOL_CACHE) {
        $InstallRoot = Join-Path $env:RUNNER_TOOL_CACHE "llvm/$Version"
    } else {
        $InstallRoot = Join-Path $env:LOCALAPPDATA "tessera/llvm/$Version"
    }
}

$InstallRoot = [IO.Path]::GetFullPath($InstallRoot)
$binDir = Join-Path $InstallRoot 'bin'
$clang = Join-Path $binDir 'clang-cl.exe'
$major = $Version.Split('.')[0]
$resourceInclude = Join-Path $InstallRoot "lib/clang/$major/include"

function Get-ClangVersion {
    if (-not (Test-Path -LiteralPath $clang)) { return $null }
    $line = (& $clang --version | Select-Object -First 1)
    if ($line -match 'clang version (\d+\.\d+\.\d+)') { return $Matches[1] }
    return $null
}

$current = Get-ClangVersion
if ($current -eq $Version -and (Test-Path -LiteralPath $resourceInclude)) {
    Write-Host "LLVM $Version already installed at $InstallRoot."
} else {
    $archiveName = "clang+llvm-$Version-x86_64-pc-windows-msvc.tar.xz"
    $encodedName = [Uri]::EscapeDataString($archiveName)
    $url = "https://github.com/llvm/llvm-project/releases/download/llvmorg-$Version/$encodedName"
    $tempArchive = Join-Path ([IO.Path]::GetTempPath()) "tessera-$archiveName"

    Write-Host "Downloading LLVM $Version from $url..."
    try {
        if (Get-Command curl.exe -ErrorAction SilentlyContinue) {
            & curl.exe -fsSL -o $tempArchive $url
            if ($LASTEXITCODE -ne 0) { throw "curl.exe failed to download $url ($LASTEXITCODE)." }
        } else {
            $ProgressPreference = 'SilentlyContinue'
            Invoke-WebRequest -Uri $url -OutFile $tempArchive -UseBasicParsing
        }
        $actualHash = (Get-FileHash -LiteralPath $tempArchive -Algorithm SHA256).Hash.ToLowerInvariant()
        $expectedHash = $Sha256.ToLowerInvariant()
        if ($actualHash -ne $expectedHash) {
            throw "SHA-256 mismatch for ${archiveName}: expected $expectedHash, got $actualHash."
        }

        if (Test-Path -LiteralPath $InstallRoot) {
            Remove-Item -LiteralPath $InstallRoot -Recurse -Force
        }
        New-Item -ItemType Directory -Force -Path $InstallRoot | Out-Null

        Write-Host "Extracting $archiveName to $InstallRoot..."
        & tar -xf $tempArchive -C $InstallRoot --strip-components=1
        if ($LASTEXITCODE -ne 0) {
            throw "tar extraction of $archiveName failed ($LASTEXITCODE)."
        }
    } finally {
        if (Test-Path -LiteralPath $tempArchive) {
            Remove-Item -LiteralPath $tempArchive -Force -ErrorAction SilentlyContinue
        }
    }

    $current = Get-ClangVersion
}

if ($current -ne $Version) {
    throw "clang-cl at $clang reports '$current', expected '$Version'."
}
if (-not (Test-Path -LiteralPath $resourceInclude)) {
    throw "The LLVM $Version resource headers are missing under lib/clang/$major."
}

$env:PATH = $binDir + [IO.Path]::PathSeparator + $env:PATH
if ($env:GITHUB_PATH) {
    Add-Content -LiteralPath $env:GITHUB_PATH -Value $binDir -Encoding utf8
}

Write-Host "clang-cl $current at $clang."
