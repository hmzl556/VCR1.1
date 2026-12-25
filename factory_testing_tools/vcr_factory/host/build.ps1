param(
    [string] $OutputDirectory = (Join-Path $PSScriptRoot 'out'),
    [switch] $HostOnly
)
$ErrorActionPreference = 'Stop'
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$out = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
if (!$HostOnly) { & (Join-Path $PSScriptRoot 'sbc_decoder\build.ps1') }
$source = @('Program.cs','FactorySupport.cs','FactoryWorkflow.cs','FactoryDashboard.cs','FirmwarePage.cs','FirmwareTransfer.cs','RssiSampling.cs','StationRecords.cs','StationConfigDialog.cs','RemoteKeyPanel.cs','WaveformView.cs','WavePlayback.cs','ProjectListView.cs' | ForEach-Object { Join-Path $PSScriptRoot $_ })
$remote = Join-Path $PSScriptRoot 'assets\RemoteReference.png'
$icon = Join-Path $PSScriptRoot 'assets\VCRFactory.ico'
$stamp = [DateTime]::Now.ToString('yyyyMMddHHmm',[Globalization.CultureInfo]::InvariantCulture)
$buildInfo = Join-Path $out ('build-' + [Guid]::NewGuid().ToString('N') + '.cs')
try {
    [IO.File]::WriteAllText($buildInfo,'namespace VcrFactory { internal static class BuildInfo { public const string Timestamp = "' + $stamp + '"; } }')
    $source += $buildInfo
    $test = Join-Path $out 'ProtocolTest.exe'
    & $csc /nologo /target:exe /codepage:65001 /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll "/win32icon:$icon" "/resource:$remote,VCRFactory.RemoteReference" "/out:$test" @source
    if ($LASTEXITCODE -ne 0) { throw 'Self-test build failed' }
    & $test --self-test
    if ($LASTEXITCODE -ne 0) { throw 'Self-test failed' }
    $exe = Join-Path $out 'VCRFactory.exe'
    & $csc /nologo /target:winexe /codepage:65001 /optimize+ /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll "/win32icon:$icon" "/resource:$remote,VCRFactory.RemoteReference" "/out:$exe" @source
    if ($LASTEXITCODE -ne 0) { throw 'Host build failed' }
    "Host: $exe"
    "Build time: $stamp"
} finally {
    if (Test-Path -LiteralPath $buildInfo) { Remove-Item -LiteralPath $buildInfo }
}
