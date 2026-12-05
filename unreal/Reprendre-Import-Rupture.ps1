[CmdletBinding()]
param(
    [string]$UnrealRoot = 'D:\Program Files\UE_5.8',
    [string]$Export,
    [ValidatePattern('^[A-Za-z0-9_]+$')][string]$Sector,
    [ValidateRange(1,12)][int]$BatchSize = 4
)

$ErrorActionPreference = 'Stop'
if (!$Export) { $Export = if ($env:RUPTURE_EXPORT) { $env:RUPTURE_EXPORT } else { Join-Path $PSScriptRoot 'Generated\Pilot' } }
if (!$Sector) { $Sector = if ($env:RUPTURE_SECTOR) { $env:RUPTURE_SECTOR } else { 'Pilot' } }
$Export = [IO.Path]::GetFullPath($Export)
$editor = Join-Path $UnrealRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$project = Join-Path $PSScriptRoot 'RupturePC.uproject'
$importer = Join-Path $PSScriptRoot 'Tools\import-pilot.py'
$stateFile = Join-Path $Export 'unreal-import-state.json'
$marker = Join-Path $Export 'drive-import-complete.txt'
foreach ($file in @($editor,$project,$importer,(Join-Path $Export 'manifest.json'))) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Fichier absent : $file" }
}

$existing = Get-CimInstance Win32_Process -Filter "Name='UnrealEditor.exe' OR Name='UnrealEditor-Cmd.exe'" |
    Where-Object { $_.CommandLine -like "*$project*" }
if ($existing) { throw 'Une autre instance de ce projet est ouverte. Fermer cette instance avant de reprendre.' }

$logDir = Join-Path $PSScriptRoot ('Saved\Logs\Import-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$cache = if ($env:RUPTURE_CACHE) { $env:RUPTURE_CACHE } else { Join-Path $PSScriptRoot 'Saved\RuptureCache' }
foreach ($directory in @($logDir,"$cache\Temp","$cache\DDC","$cache\Zen")) {
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}
$env:TEMP = $env:TMP = "$cache\Temp"
[Environment]::SetEnvironmentVariable('UE-LocalDataCachePath',"$cache\DDC",'Process')
[Environment]::SetEnvironmentVariable('UE-ZenDataPath',"$cache\Zen",'Process')
$env:RUPTURE_EXPORT = $Export
$env:RUPTURE_SECTOR = $Sector
$env:RUPTURE_HEADLESS = '1'

$logical = [Environment]::ProcessorCount
$unused = [Math]::Max(0,$logical-1)
$ini = @(
    '[/Script/Engine.RendererSettings]:r.GenerateMeshDistanceFields=0',
    '[/Script/EngineSettings.GameMapsSettings]:EditorStartupMap=/Engine/Maps/Templates/Template_Default',
    '[SystemSettings]:r.MeshCardRepresentation=0',
    '[SystemSettings]:Editor.AsyncAssetCompilation=0',
    '[SystemSettings]:Editor.AsyncStaticMeshCompilation=0',
    "[DevOptions.Shaders]:ShaderCompilerCoreCountThreshold=$($logical+1)",
    "[DevOptions.Shaders]:NumUnusedShaderCompilingThreads=$unused",
    "[DevOptions.Shaders]:NumUnusedShaderCompilingThreadsDuringGame=$unused",
    '[DevOptions.Shaders]:MaxShaderJobBatchSize=1'
) -join ','

function Invoke-ImportPass([string]$Mode,[int]$Pass) {
    $env:RUPTURE_IMPORT_RUN_ID = [guid]::NewGuid().ToString('N')
    $env:RUPTURE_IMPORT_MODE = $Mode
    $env:RUPTURE_IMPORT_BATCH = [string]$BatchSize
    $log = Join-Path $logDir ('{0:00}-{1}.log' -f $Pass,$Mode)
    $arguments = @(
        ('"{0}"' -f $project),'/Engine/Maps/Templates/Template_Default',('-ExecutePythonScript="{0}"' -f $importer),
        '-nullrhi','-unattended','-nosplash','-nosound','-nop4','-NoXGE','-NoFASTBuild','-NoUBA',
        '-noerrordialogs','-stdout','-FullStdOutLogOutput','-corelimit=4',('-abslog="{0}"' -f $log),("-ini:Engine:$ini")
    )
    Write-Host "Rupture $Mode, passage $Pass, taille $BatchSize. Journal $log"
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru -RedirectStandardOutput "$log.stdout" -RedirectStandardError "$log.stderr"
    $process.WaitForExit()
    $exitCode = $process.ExitCode
    $state = if (Test-Path -LiteralPath $stateFile) {Get-Content -LiteralPath $stateFile -Raw | ConvertFrom-Json}
    if ($exitCode -ne 0 -or $state.state -eq 'failed' -or $state.run -ne $env:RUPTURE_IMPORT_RUN_ID) {
        $oom = (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -Pattern 'Ran out of memory|OUT_OF_MEMORY|Embree error: out of memory' -Quiet)
        return @{State='failed';Oom=$oom;Log=$log;Exit=$exitCode}
    }
    return @{State=$state.state;Log=$log;Step=$state.step;Total=$state.total}
}

if (!(Test-Path -LiteralPath $marker)) {
    $pass = 0
    do {
        $result = Invoke-ImportPass 'assets' (++$pass)
        if ($result.State -eq 'failed' -and $result.Oom -and $BatchSize -gt 1) {
            $BatchSize = [Math]::Max(1,[int][Math]::Floor($BatchSize/2))
            Write-Host "Pression memoire. Reprise avec $BatchSize ressource(s) par passage."
            continue
        }
        if ($result.State -notin @('batch-saved','assets-ready')) {
            throw "Import interrompu. Les ressources validees sont conservees. Journal : $($result.Log)"
        }
    } until ($result.State -eq 'assets-ready')
} else { $pass=0 }

$result = Invoke-ImportPass 'assemble' (++$pass)
if ($result.State -ne 'complete') { throw "Assemblage interrompu. Journal : $($result.Log)" }
Write-Host 'Carte assemblee et sauvegardee.'

