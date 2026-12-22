param(
    [string]$Sdk = '',
    [string]$Keil = 'D:\MDK5.36\UV4\UV4.exe',
    [string]$Python = 'C:\Users\hmzl556\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe'
)
$ErrorActionPreference = 'Stop'
$stage = Join-Path $PSScriptRoot 'keil'
$prj = Join-Path $stage 'demo\ble\dt_sdk\prj'
$project = Join-Path $prj 'VCR_Dongle_A01.uvprojx'
if (!(Test-Path -LiteralPath $project)) {
    if (!$Sdk) { throw 'First build: specify -Sdk with the BARROT DAT SDK directory' }
    $repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..'))
    & $Python (Join-Path $PSScriptRoot 'prepare.py') $Sdk $stage --debug-template (Join-Path $repo 'bleuart\prj\ble_dtss.uvoptx')
    if ($LASTEXITCODE -ne 0) { throw 'SDK preparation failed' }
}
& $Python (Join-Path $PSScriptRoot 'ir_bridge_patch.py')
if ($LASTEXITCODE -ne 0) { throw 'IR probe bridge patch failed' }
$log = Join-Path $prj 'build.log'
$proc = Start-Process -FilePath $Keil -ArgumentList @('-r',('"'+$project+'"'),'-j0','-o',('"'+$log+'"')) -WindowStyle Hidden -Wait -PassThru
$report = Get-Content -LiteralPath $log -Raw
$report
if ($report -notmatch '0 Error\(s\),') { throw "Dongle build failed: $log" }
$out = Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Force -Path $out | Out-Null
Copy-Item -LiteralPath (Join-Path $prj 'Objects\dt.hex') -Destination (Join-Path $out 'VCR_Dongle_A01.hex') -Force
Copy-Item -LiteralPath (Join-Path $prj 'bin\APP.bin') -Destination (Join-Path $out 'VCR_Dongle_A01.bin') -Force
Copy-Item -LiteralPath $log -Destination (Join-Path $out 'build.log') -Force
Get-FileHash -Algorithm SHA256 (Join-Path $out 'VCR_Dongle_A01.hex')
"Keil project: $project"
