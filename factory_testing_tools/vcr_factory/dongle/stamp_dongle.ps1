$ErrorActionPreference = 'Stop'
$header = Join-Path $PSScriptRoot '..\user\src\vcr_dongle_version.h'
$format = 'yyyyMMddHHmm'
$culture = [Globalization.CultureInfo]::InvariantCulture
$version = [DateTime]::Now.ToString($format, $culture)
if (Test-Path -LiteralPath $header) {
    $previous = [regex]::Match([IO.File]::ReadAllText($header), '"([0-9]{12})"').Groups[1].Value
    # Wait for a distinct timestamp when two builds start in the same local minute.
    while ($version -eq $previous) {
        Start-Sleep -Milliseconds 500
        $version = [DateTime]::Now.ToString($format, $culture)
    }
}
[IO.File]::WriteAllText($header, "#define VCR_DONGLE_VERSION `"$version`"`r`n", [Text.Encoding]::ASCII)
Write-Output "Dongle firmware version: $version"
