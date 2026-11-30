param(
  [string]$GameDir = (Join-Path $PSScriptRoot '..\Dist\Windows'),
  [string]$SmokeReport = (Join-Path $PSScriptRoot '..\Dist\RuptureSmokeResult.txt'),
  [string]$OutputDir = (Join-Path $PSScriptRoot '..\Dist\Installer')
)
$ErrorActionPreference = 'Stop'
$GameDir = (Resolve-Path $GameDir).Path
$exe = Join-Path $GameDir 'RupturePC.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Executable du jeu absent.' }
if (!(Test-Path -LiteralPath $SmokeReport -PathType Leaf)) { throw 'Test de conduite absent.' }
if (!(Get-Content -Raw -LiteralPath $SmokeReport).StartsWith('RUPTURE_SMOKE_PASS ')) { throw 'Test du jeu non valide.' }
if ((Get-Item -LiteralPath $SmokeReport).LastWriteTimeUtc -lt (Get-Item -LiteralPath $exe).LastWriteTimeUtc) { throw 'Test perime.' }
$region = Join-Path $GameDir 'RupturePC\Content\RuptureRegion'
& python (Join-Path $PSScriptRoot 'verify-region-runtime.py') $region
if ($LASTEXITCODE -ne 0) { throw 'Donnees regionales invalides.' }
$compiler = Get-Command ISCC.exe -ErrorAction SilentlyContinue
if ($compiler) { $iscc = $compiler.Source }
else {
  $iscc = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Inno Setup 6\ISCC.exe'
  if (!(Test-Path -LiteralPath $iscc)) { throw 'Inno Setup 6 doit etre installe sur la machine de compilation.' }
}
New-Item -ItemType Directory -Force $OutputDir | Out-Null
$OutputDir = (Resolve-Path $OutputDir).Path
$installer = Join-Path $OutputDir 'Rupture_Installation.exe'
if (Test-Path -LiteralPath $installer) { Remove-Item -LiteralPath $installer }
& $iscc "/DGameDir=$GameDir" "/DOutputFolder=$OutputDir" (Join-Path $PSScriptRoot '..\Installer\Rupture.iss')
if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $installer)) { throw 'Creation de l installateur echouee.' }
$hash = Get-FileHash -Algorithm SHA256 -LiteralPath $installer
"$($hash.Hash.ToLowerInvariant())  Rupture_Installation.exe" | Set-Content -Encoding ASCII (Join-Path $OutputDir 'SHA256.txt')
Write-Host "Installateur cree : $installer"
