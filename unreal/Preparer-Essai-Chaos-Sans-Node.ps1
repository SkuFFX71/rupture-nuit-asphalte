# Rupture Chaos: prepare an isolated test copy, not an installer.
# Run from Windows PowerShell. No administrator rights needed.
param(
    [string]$Destination = 'D:\Rupture-Essai-Chaos',
    [string]$PilotSource = 'D:\rupture\Generated\Pilot',
    [string]$RegionArchive = '',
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
$toolPaths = @('D:\StreetForge\Logiciels\Git\cmd','D:\StreetForge\Logiciels\Python') |
    Where-Object { Test-Path -LiteralPath $_ -PathType Container }
if ($toolPaths) { $env:Path = ($toolPaths -join ';') + ';' + $env:Path }
foreach ($cmd in @('git.exe','python.exe')) { Get-Command $cmd -CommandType Application -ErrorAction Stop | Out-Null }
if (!$RegionArchive) {
    $artifact = 'rupture-unreal-region-R04-source-2K.zip'
    $RegionArchive = @((Join-Path 'D:\' $artifact),(Join-Path (Join-Path $env:USERPROFILE 'Downloads') $artifact)) |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
}
if (!$RegionArchive -or !(Test-Path -LiteralPath $RegionArchive -PathType Leaf)) {
    throw 'ZIP R04 introuvable. Telecharger rupture-unreal-region-R04-source-2K.zip sur D: ou dans Telechargements.'
}
$RegionArchive = (Resolve-Path -LiteralPath $RegionArchive).ProviderPath
$sha = (Get-FileHash -LiteralPath $RegionArchive -Algorithm SHA256).Hash
if ($sha -ne '89e8e142f553f399a13e2aaf8be793c132c00bb51b07c97e59a2ce7c6f7dfe4c') {
    throw 'Le ZIP ne correspond pas au paquet GitHub R04 verifie. Ne pas le decompresser.'
}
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
    Write-Host '[2/4] Import des donnees regionales deja calculees, sans Node'
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($RegionArchive)
    try {
        $items = @($archive.Entries | Where-Object { $_.FullName -cmatch '^(?:[^/]+/)*Content/RuptureRegion/(?:index\.json|destinations\.json|-?\d+_-?\d+\.(?:rup|routes\.json))$' })
        $itemNames = @($items | ForEach-Object { $_.Name })
        if ($items.Count -lt 4022 -or 'index.json' -notin $itemNames -or 'destinations.json' -notin $itemNames -or @($itemNames | Sort-Object -Unique).Count -ne $items.Count) {
            throw 'Le ZIP ne contient pas une carte regionale R04 complete.'
        }
        New-Item -ItemType Directory -Force -Path $region | Out-Null
        foreach ($item in $items) {
            $target = Join-Path $region $item.Name
            [IO.Compression.ZipFileExtensions]::ExtractToFile($item,$target,$true)
        }
    } finally { $archive.Dispose() }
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
