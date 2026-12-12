$ErrorActionPreference = 'Stop'
$projectRoot = $PSScriptRoot
$pio = Get-Command pio -ErrorAction SilentlyContinue
if ($pio) { $pioExe = $pio.Source }
else { $pioExe = Join-Path $env:USERPROFILE '.platformio\penv\Scripts\pio.exe' }
if (-not (Test-Path -LiteralPath $pioExe)) { throw 'Install PlatformIO before building.' }
$pythonExe = Join-Path (Split-Path $pioExe) 'python.exe'
if (-not (Test-Path -LiteralPath $pythonExe)) { $pythonExe = (Get-Command python -ErrorAction Stop).Source }
$env:PYTHONIOENCODING = 'utf-8'
if (-not (Test-Path -LiteralPath (Join-Path $projectRoot 'src\secrets.h'))) {
    Copy-Item -LiteralPath (Join-Path $projectRoot 'src\secrets.example.h') -Destination (Join-Path $projectRoot 'src\secrets.h')
}
& $pythonExe (Join-Path $projectRoot 'tools\make_web.py')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$header = Get-Content -LiteralPath (Join-Path $projectRoot 'src\buster.h') -Raw
$version = [regex]::Match($header, '#define\s+FW_VERSION\s+"([^"]+)"').Groups[1].Value
$descriptionPath = Join-Path $projectRoot '.pio\build\esp32s3-eth\project_description.json'
$cachePath = Join-Path $projectRoot '.pio\build\esp32s3-eth\CMakeCache.txt'
if ((Test-Path -LiteralPath $descriptionPath) -and (Test-Path -LiteralPath $cachePath)) {
    $description = Get-Content -LiteralPath $descriptionPath -Raw | ConvertFrom-Json
    if ($description.project_version -ne $version) { Remove-Item -LiteralPath $cachePath -Force }
}
& $pioExe run -d $projectRoot -e esp32s3-eth -j 6
exit $LASTEXITCODE
