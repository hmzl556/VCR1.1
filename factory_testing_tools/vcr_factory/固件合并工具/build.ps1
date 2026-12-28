param(
    [string] $OutputName = 'VCR固件合并工具.exe'
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path -LiteralPath $csc)) {
    throw "csc.exe not found: $csc (need .NET Framework 4.x)"
}
$iconScript = Join-Path $here 'assets\make_icon.ps1'
if (Test-Path -LiteralPath $iconScript) { & $iconScript }
$icon = Join-Path $here 'assets\VCRHexMerge.ico'
if (!(Test-Path -LiteralPath $icon)) { throw "Missing icon: $icon" }
$sources = @('Program.cs', 'HexMergeCore.cs', 'MainForm.cs') | ForEach-Object { Join-Path $here ('src\' + $_) }
$token = [Guid]::NewGuid().ToString('N')
$stamp = [DateTime]::Now.ToString('yyyyMMddHHmm', [Globalization.CultureInfo]::InvariantCulture)
$buildInfo = Join-Path $env:TEMP ('vcr_hex_merge_build_' + $token + '.cs')
$selftest = Join-Path $env:TEMP ('vcr_hex_merge_selftest_' + $token + '.exe')
$log = Join-Path $env:TEMP ('vcr_hex_merge_selftest_' + $token + '.txt')
try {
    [IO.File]::WriteAllText($buildInfo, 'namespace VcrHexMerge { internal static class BuildInfo { internal const string Timestamp = "' + $stamp + '"; } }')
    $sources += $buildInfo
    try {
        & $csc /nologo /target:exe /codepage:65001 /optimize+ /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "/out:$selftest" @sources
        if ($LASTEXITCODE -ne 0) { throw 'Self-test build failed' }
        & $selftest --self-test $log
        $code = $LASTEXITCODE
        if (Test-Path -LiteralPath $log) {
            Get-Content -LiteralPath $log -Encoding UTF8 | ForEach-Object { $_ }
        }
        if ($code -ne 0) { throw "Self-test failed (exit $code)" }
    }
    finally {
        if (Test-Path -LiteralPath $selftest) { Remove-Item -LiteralPath $selftest -Force }
        if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Force }
    }
    $exe = Join-Path $here $OutputName
    & $csc /nologo /target:winexe /codepage:65001 /optimize+ /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "/win32icon:$icon" "/out:$exe" @sources
    if ($LASTEXITCODE -ne 0) { throw 'GUI build failed' }
    "Built: $exe"
    "Build time: $stamp"
    "SHA256: $((Get-FileHash -Algorithm SHA256 -LiteralPath $exe).Hash.ToLower())"
}
finally {
    if (Test-Path -LiteralPath $buildInfo) { Remove-Item -LiteralPath $buildInfo -Force }
}
