# Builds OpenSSL for Windows on x86-64 into ./windows/lib, from the source that native.sh pins, with its patch and its
# choice of parts. Needs Visual Studio's C++ tools, git, and a Windows Perl (Strawberry has nasm too).
param([string]$Work = (Join-Path $env:TEMP 'bquic-openssl'))
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$sh = Get-Content -Raw "$here\native.sh"
$version = [regex]::Match($sh, '(?m)^OPENSSL=(\S+)').Groups[1].Value
$hash = [regex]::Match($sh, '(?m)^OPENSSL_SHA256=(\S+)').Groups[1].Value
$options = [regex]::Match($sh, '(?s)no-shared.*?no-ui-console').Value -replace '\\', ' ' -split '\s+' | Where-Object { $_ }

New-Item -ItemType Directory -Force $Work | Out-Null
$tar = "$Work\openssl.tar.gz"
if (-not (Test-Path $tar)) { Invoke-WebRequest "https://github.com/openssl/openssl/releases/download/openssl-$version/openssl-$version.tar.gz" -OutFile $tar }
if ((Get-FileHash $tar).Hash -ne $hash) { throw 'the hash of the source is not the pinned one' }
tar -xf $tar -C $Work
$src = "$Work\openssl-$version"
Push-Location $src
try {
    git apply --directory= --unsafe-paths "$here\openssl.patch"
    if ($LASTEXITCODE) { throw 'the patch does not apply' }
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products * -latest -property installationPath
    $configure = "perl Configure VC-WIN64A --prefix=C:\nonexistent --libdir=lib --openssldir=C:\nonexistent\ssl $($options -join ' ')"
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && $configure >configure.log 2>&1 && nmake /nologo build_libs >make.log 2>&1"
    if ($LASTEXITCODE) { Get-Content make.log, configure.log -Tail 30 -ErrorAction SilentlyContinue; throw 'OpenSSL did not build' }
    New-Item -ItemType Directory -Force "$here\windows\lib" | Out-Null
    Copy-Item libssl.lib "$here\windows\lib\ssl.lib"
    Copy-Item libcrypto.lib "$here\windows\lib\crypto.lib"
} finally { Pop-Location }
