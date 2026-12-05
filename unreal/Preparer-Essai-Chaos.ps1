# Rupture Chaos: prepare an isolated test copy, not an installer.
# Run from Windows PowerShell. No administrator rights needed.
param(
    [string]$Destination = 'D:\Rupture-Essai-Chaos',
    [string]$PilotSource = 'D:\rupture\Generated\Pilot',
    [string]$UnrealRoot = 'D:\Program Files\UE_5.8'
)
$ErrorActionPreference = 'Stop'
$repo = 'https://github.com/SkuFFX71/rupture-nuit-asphalte.git'
$branch = 'unreal-essai-chaos'
$Destination = [IO.Path]::GetFullPath($Destination)
if ($Destination -notmatch '^D:\\[^\\]') { throw 'Choisir un nouveau dossier sur D:.' }
$Editor = Join-Path $UnrealRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$Build = Join-Path $UnrealRoot 'Engine\Build\BatchFiles\Build.bat'
foreach ($file in @($Editor,$Build,(Join-Path $PilotSource 'manifest.json'),(Join-Path $PilotSource 'traffic-routes.json'),(Join-Path $PilotSource 'vehicle-library.json'))) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Fichier requis absent : $file" }
}
$PilotSource = (Resolve-Path -LiteralPath $PilotSource).ProviderPath
if ($PilotSource.StartsWith($Destination.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Le kit source doit etre hors du dossier de test.' }
foreach ($cmd in @('git.exe','node.exe','python.exe')) { Get-Command $cmd -ErrorAction Stop | Out-Null }
$nodeVersion = & node.exe -p 'process.versions.node'
if ($LASTEXITCODE -ne 0 -or ([version]$nodeVersion).Major -lt 22) { throw 'Node.js 22 ou plus recent est requis.' }
$manifest = Get-Content -Raw -LiteralPath (Join-Path $PilotSource 'manifest.json') | ConvertFrom-Json
if ($manifest.resolution -ne '2K') { throw 'Le kit pilote source doit etre en 2K.' }

if (!(Test-Path -LiteralPath $Destination)) {
    & git.exe clone --depth 1 --sparse --branch $branch $repo $Destination
    if ($LASTEXITCODE -ne 0) { throw 'Le telechargement GitHub a echoue.' }
} else {
    if (!(Test-Path -LiteralPath (Join-Path $Destination '.git'))) { throw 'Dossier deja utilise. Choisir un autre dossier de test.' }
    $origin = & git.exe -C $Destination remote get-url origin
    $currentBranch = & git.exe -C $Destination branch --show-current
    if ($origin -ne $repo -or $currentBranch -ne $branch) { throw 'Ne pas utiliser ce dossier : ce n est pas la copie de test attendue.' }
}
$project = Join-Path $Destination 'unreal'
& git.exe -C $Destination sparse-checkout set unreal bfc
if ($LASTEXITCODE -ne 0) { throw 'Impossible de recuperer les dossiers du projet.' }
$cache = Join-Path $Destination 'Cache-Essai'
$env:TEMP = Join-Path $cache 'Temp'
$env:TMP = $env:TEMP
$env:UE_LocalDataCachePath = Join-Path $cache 'DDC'
[Environment]::SetEnvironmentVariable('UE-LocalDataCachePath',(Join-Path $cache 'DDC'),'Process')
[Environment]::SetEnvironmentVariable('UE-ZenDataPath',(Join-Path $cache 'Zen'),'Process')
New-Item -ItemType Directory -Force -Path $env:TEMP,(Join-Path $cache 'DDC'),(Join-Path $cache 'Zen') | Out-Null
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:RUPTURE_EXPORT = Join-Path $project 'Generated\Pilot'
$env:RUPTURE_SECTOR = 'Pilot'
$region = Join-Path $project 'Content\RuptureRegion'
function Run-Step($exe, [string[]]$arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "Echec : $exe (code $LASTEXITCODE)" }
}
Push-Location -LiteralPath $project
try {
    Write-Host '[1/4] Verification et reprise du kit 2K'
    Run-Step 'python.exe' @('Tools\verify-export.py',$PilotSource)
    Run-Step 'python.exe' @('Tools\verify-gameplay.py',$PilotSource)
    if (!(Test-Path -LiteralPath $env:RUPTURE_EXPORT)) {
        New-Item -ItemType Directory -Force -Path $env:RUPTURE_EXPORT | Out-Null
    }
    if (!(Test-Path -LiteralPath (Join-Path $env:RUPTURE_EXPORT 'drive-import-complete.txt'))) {
        Get-ChildItem -LiteralPath $PilotSource | Where-Object { $_.Name -notin @('cache','drive-import-complete.txt','unreal-import-state.json') } |
            ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $env:RUPTURE_EXPORT -Recurse -Force }
    }
    Run-Step 'python.exe' @('Tools\verify-gameplay.py',$env:RUPTURE_EXPORT)
    Write-Host '[2/4] Creation et verification de la carte regionale'
    if (!(Test-Path -LiteralPath (Join-Path $region 'destinations.json'))) {
        Run-Step 'node.exe' @('Tools\pack-region-runtime.mjs','--out',$region)
        Run-Step 'python.exe' @('Tools\build-region-traffic.py',$region)
        Run-Step 'python.exe' @('Tools\build-destinations.py',$region)
    }
    Run-Step 'python.exe' @('Tools\verify-region-runtime.py',$region)
    Write-Host '[3/4] Compilation Unreal 5.8'
    $uproject = Join-Path $project 'RupturePC.uproject'
    Run-Step $Build @('RupturePCEditor','Win64','Development',"-Project=$uproject",'-WaitMutex','-NoHotReloadFromIDE','-NoUBA','-NoUbaLocal','-MaxParallelActions=1')
    Write-Host '[4/4] Ouverture d Unreal. Attendre la fin de l import.'
    $import = Join-Path $project 'Tools\import-pilot.py'
    Run-Step $Editor @($uproject,"-ExecutePythonScript=$import")
} finally {
    Pop-Location
}
