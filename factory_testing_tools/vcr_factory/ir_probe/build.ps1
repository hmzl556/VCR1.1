param([string]$Keil='D:\MDK5.36\UV4\UV4.exe',
      [string]$Python='C:\Users\hmzl556\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe')
$ErrorActionPreference='Stop'
& $Python (Join-Path $PSScriptRoot 'prepare.py')
if($LASTEXITCODE -ne 0){throw 'IR probe project preparation failed'}
$prj=Join-Path $PSScriptRoot 'keil\VCR_IR_Probe_Standalone.uvprojx'
$log=Join-Path $PSScriptRoot 'keil\build.log'
$proc=Start-Process -FilePath $Keil -ArgumentList @('-r',('"'+$prj+'"'),'-j0','-o',('"'+$log+'"')) -WindowStyle Hidden -Wait -PassThru
$report=Get-Content -LiteralPath $log -Raw
$report
if($report -notmatch '0 Error\(s\),'){throw 'IR probe build failed'}
$out=Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Force -Path $out | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'keil\Objects\VCR_IR_Probe_Standalone.hex') -Destination (Join-Path $out 'VCR_IR_Probe_Standalone.hex') -Force
Get-FileHash -Algorithm SHA256 (Join-Path $out 'VCR_IR_Probe_Standalone.hex')
