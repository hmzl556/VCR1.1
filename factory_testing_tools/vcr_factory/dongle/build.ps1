param(
    [string]$Sdk = '',
    [string]$FlashAlgorithm = '',
    [string]$Stage = (Join-Path $PSScriptRoot 'keil'),
    [string]$Keil = 'D:\MDK5.36\UV4\UV4.exe',
    [string]$Python = 'C:\Users\hmzl556\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe'
)
$ErrorActionPreference = 'Stop'
$stage = [IO.Path]::GetFullPath($Stage)
$prj = Join-Path $stage 'demo\ble\dt_sdk\prj'
$project = Join-Path $prj 'VCR_Dongle_A01.uvprojx'
if (!(Test-Path -LiteralPath $project)) {
    if (!$Sdk) { throw 'First build: specify -Sdk with the BARROT DAT SDK directory' }
    $repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..'))
    & $Python (Join-Path $PSScriptRoot 'prepare.py') $Sdk $stage --debug-template (Join-Path $repo 'bleuart\prj\ble_dtss.uvoptx')
    if ($LASTEXITCODE -ne 0) { throw 'SDK preparation failed' }
}
& $Python (Join-Path $PSScriptRoot 'ir_bridge_patch.py') $stage
if ($LASTEXITCODE -ne 0) { throw 'IR probe bridge patch failed' }
if (!$FlashAlgorithm -and $Sdk) {
    $FlashAlgorithm = Join-Path $Sdk 'demo\ble\dt_sdk\tools\dfu\Image\Image\BR1601A01_Download_Tool\JLink_V632\Devices\Barrot\BR1601A01.FLM'
}
if (!$FlashAlgorithm -or !(Test-Path -LiteralPath $FlashAlgorithm)) {
    throw 'Specify -FlashAlgorithm with the BARROT r6103 loader whose FlashDevice is BR1601A02 (512 KiB)'
}
& $Python (Join-Path $PSScriptRoot 'flash_patch.py') $FlashAlgorithm $stage
if ($LASTEXITCODE -ne 0) { throw 'Factory SWD patch failed' }
$log = Join-Path $prj 'build.log'
$proc = Start-Process -FilePath $Keil -ArgumentList @('-r',('"'+$project+'"'),'-j0','-o',('"'+$log+'"')) -WindowStyle Hidden -Wait -PassThru
$report = Get-Content -LiteralPath $log -Raw
$report
if ($report -notmatch '0 Error\(s\),') { throw "Dongle build failed: $log" }
$image = Join-Path $prj 'bin\APP.bin'
$versionHeader = Join-Path $prj '..\user\src\vcr_dongle_version.h'
$version = [regex]::Match([IO.File]::ReadAllText($versionHeader), '"([0-9]{12})"').Groups[1].Value
if (!$version -or ![Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($image)).Contains("+VCRFTVER:$version")) {
    throw 'Dongle image is missing its build version'
}
$out = Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Force -Path $out | Out-Null
Copy-Item -LiteralPath (Join-Path $prj 'Objects\dt.hex') -Destination (Join-Path $out 'VCR_Dongle_A01.hex') -Force
Copy-Item -LiteralPath $image -Destination (Join-Path $out 'VCR_Dongle_A01.bin') -Force
Copy-Item -LiteralPath $log -Destination (Join-Path $out 'build.log') -Force
Get-FileHash -Algorithm SHA256 (Join-Path $out 'VCR_Dongle_A01.hex')
"Keil project: $project"
"Dongle firmware version: $version"
