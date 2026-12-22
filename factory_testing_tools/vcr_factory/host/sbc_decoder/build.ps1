$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio C++ build tools required to build VCRSbcDecode' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 compiler not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$out = Join-Path (Split-Path $PSScriptRoot -Parent) 'out'
New-Item -ItemType Directory -Force -Path $out | Out-Null
Push-Location $PSScriptRoot
try {
    $cmd = 'call "' + $vcvars + '" >nul && cl /nologo /std:c11 /O2 /MT /W3 /FI msvc_compat.h /I . /I libsbc /Fo"..\out\\" /Fe"..\out\VCRSbcDecode.exe" decode.c libsbc\sbc.c libsbc\sbc_primitives.c /link /NOLOGO'
    & cmd.exe /d /c $cmd
    if ($LASTEXITCODE -ne 0) { throw 'SBC decoder build failed' }
} finally { Pop-Location }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'libsbc\COPYING.LIB') -Destination (Join-Path $out 'libsbc-LICENSE.txt')
