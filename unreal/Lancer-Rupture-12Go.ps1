[CmdletBinding()]
param(
    [ValidateSet('720p','1080p')][string]$Profil = '1080p',
    [string]$UnrealRoot = 'D:\Program Files\UE_5.8',
    [switch]$QualiteComplete,
    [switch]$Chaos
)

$ErrorActionPreference = 'Stop'
$editor = Join-Path $UnrealRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$project = Join-Path $PSScriptRoot 'RupturePC.uproject'
$map = '/Game/Rupture/Pilot/Maps/L_Abergement_Region'
$report = Join-Path $PSScriptRoot 'Generated\Pilot\drive-import-complete.txt'
if (!(Test-Path -LiteralPath $editor -PathType Leaf)) { throw "Unreal introuvable : $editor" }
if (!(Test-Path -LiteralPath $report -PathType Leaf)) {
    & (Join-Path $PSScriptRoot 'Reprendre-Import-Rupture.ps1') -UnrealRoot $UnrealRoot
}
if (!(Test-Path -LiteralPath (Join-Path $PSScriptRoot 'Content\Rupture\Pilot\Maps\L_Abergement_Region.umap'))) {
    throw 'La carte ne peut pas etre ouverte. Consulter le dernier journal dans Saved\Logs.'
}
if ($Chaos) {
    $vehicle = '/Game/VehicleTemplate/Blueprints/SportsCar/BP_VehicleAdvSportsCar.BP_VehicleAdvSportsCar_C'
    $map = "${map}?game=/Script/RupturePC.RuptureChaosTrialGameMode?RuptureVehicle=$vehicle"
}
$width,$height = if ($Profil -eq '1080p') {1920,1080} else {1280,720}
$log = Join-Path $PSScriptRoot ('Saved\Logs\Jouer-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
$arguments = @($project,$map,'-game','-windowed',"-abslog=$log","-ResX=$width","-ResY=$height")
if (!$QualiteComplete) {
    $logical = [Environment]::ProcessorCount
    $unused = [Math]::Max(0,$logical-2)
    $arguments += "-ini:Engine:[/Script/Engine.RendererSettings]:r.GenerateMeshDistanceFields=0,[/Script/Engine.RendererSettings]:r.DynamicGlobalIlluminationMethod=0,[/Script/Engine.RendererSettings]:r.ReflectionMethod=2,[SystemSettings]:r.MeshCardRepresentation=0,[DevOptions.Shaders]:ShaderCompilerCoreCountThreshold=$($logical+1),[DevOptions.Shaders]:NumUnusedShaderCompilingThreadsDuringGame=$unused,[DevOptions.Shaders]:NumUnusedShaderCompilingThreads=$unused,[DevOptions.Shaders]:MaxShaderJobBatchSize=2"
    # 1080p: rendered at 67 % and upscaled (TSR) so a GTX 1050 keeps a playable frame rate; sharper textures.
    $scale = if ($Profil -eq '1080p') {',r.ScreenPercentage 67,sg.AntiAliasingQuality 2'} else {''}
    $arguments += '-ExecCmds=sg.ViewDistanceQuality 1,sg.ShadowQuality 1,sg.PostProcessQuality 0,sg.TextureQuality 2,sg.EffectsQuality 0,sg.FoliageQuality 0,r.MaxAnisotropy 8,r.DynamicGlobalIlluminationMethod 0,r.ReflectionMethod 2,r.Shadow.Virtual.Enable 0,r.VolumetricCloud 0' + $scale
}
$cache = Join-Path $PSScriptRoot 'Saved\RuptureCache'
foreach ($directory in @("$cache\Temp","$cache\DDC","$cache\Zen")) {
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}
$env:TEMP = $env:TMP = "$cache\Temp"
[Environment]::SetEnvironmentVariable('UE-LocalDataCachePath',"$cache\DDC",'Process')
[Environment]::SetEnvironmentVariable('UE-ZenDataPath',"$cache\Zen",'Process')
$commandLine = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
$process = Start-Process -FilePath $editor -ArgumentList $commandLine -WorkingDirectory $PSScriptRoot -WindowStyle Normal -PassThru
if ($process.WaitForExit(2000) -and $process.ExitCode -ne 0) {
    throw "Unreal s est termine avec le code $($process.ExitCode). Journal : $log"
}
Write-Host "Rupture demarre. Journal : $log"

