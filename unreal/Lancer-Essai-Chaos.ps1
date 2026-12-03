# Lance le mode d'essai Chaos dans une fenetre de jeu, sans passer par PIE.
[CmdletBinding()]
param(
    [ValidateSet('720p','1080p','1440p','4K')]
    [string]$Profil = '1080p',
    [string]$Projet = $PSScriptRoot,
    [string]$UnrealRoot = 'D:\Program Files\UE_5.8',
    [ValidatePattern('^/Game/[A-Za-z0-9_/]+\.[A-Za-z0-9_]+_C$')]
    [string]$Vehicule = '/Game/VehicleTemplate/Blueprints/SportsCar/BP_VehicleAdvSportsCar.BP_VehicleAdvSportsCar_C',
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$Projet = [IO.Path]::GetFullPath($Projet)
$editor = Join-Path $UnrealRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$uproject = Join-Path $Projet 'RupturePC.uproject'
$map = '/Game/Rupture/Pilot/Maps/L_Abergement_Region'
if (!(Test-Path -LiteralPath $editor -PathType Leaf)) { throw "Unreal introuvable : $editor" }
if (!(Test-Path -LiteralPath $uproject -PathType Leaf)) { throw "Projet Rupture introuvable : $uproject" }
if (!(Test-Path -LiteralPath (Join-Path $Projet 'Binaries\Win64\UnrealEditor-RupturePC.dll') -PathType Leaf)) {
    throw 'La compilation Unreal du projet doit etre terminee avant cet essai.'
}
if (!(Test-Path -LiteralPath (Join-Path $Projet 'Content\Rupture\Pilot\Maps\L_Abergement_Region.umap') -PathType Leaf)) {
    throw 'La carte de L Abergement doit etre importee avant cet essai.'
}
if (!(Test-Path -LiteralPath (Join-Path $Projet 'Content\RuptureRegion\index.json') -PathType Leaf)) {
    throw 'Les donnees regionales R04 sont manquantes.'
}
$asset = ($Vehicule -split '\.',2)[0].Substring(6).Replace('/','\')
if (!(Test-Path -LiteralPath (Join-Path $Projet "Content\$asset.uasset") -PathType Leaf)) {
    throw "Voiture Chaos absente. Migrer le Blueprint du modele Vehicle vers le dossier Content de Rupture. Reference attendue : $Vehicule"
}

# Resolution de sortie, puis pourcentage interne. 4K a 50 % = 1080p interne.
$width,$height,$scale = switch ($Profil) {
    '720p'  { 1280,720,75 }
    '1080p' { 1920,1080,75 }
    '1440p' { 2560,1440,60 }
    '4K'    { 3840,2160,50 }
}
# Changements propres a ce processus de jeu; le mode normal reste intact.
$graphics = 'sg.ViewDistanceQuality 1,sg.ShadowQuality 1,sg.PostProcessQuality 0,sg.TextureQuality 1,sg.EffectsQuality 0,sg.FoliageQuality 0,r.DynamicGlobalIlluminationMethod 0,r.ReflectionMethod 2,r.Shadow.Virtual.Enable 0,r.VolumetricCloud 0,r.ScreenPercentage ' + $scale
$travel = "${map}?game=/Script/RupturePC.RuptureChaosTrialGameMode?RuptureVehicle=$Vehicule"
$arguments = @($uproject,$travel,'-game','-windowed',"-ResX=$width","-ResY=$height","-ExecCmds=$graphics")
if ($DryRun) {
    [PSCustomObject]@{ Editor = $editor; Arguments = $arguments }
    return
}
& $editor @arguments
if ($LASTEXITCODE -ne 0) { throw "Unreal s est termine avec le code $LASTEXITCODE." }
