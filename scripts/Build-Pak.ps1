# Cook the owned blip assets and verify their standalone Pak.
#Requires -Version 7.4
param([string]$EngineRoot = (Join-Path $env:ProgramFiles 'Epic Games/UE_4.27'), [switch]$Adaptive)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path (Split-Path -Parent $root) 'agent/codex/EnemyBlips/build'
$run = Join-Path $build ('cook-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$dist = Join-Path $root 'dist'
$null = New-Item -ItemType Directory -Path $build,$run,$dist -Force
Copy-Item -LiteralPath "$root/engine/FSD/FSD.uproject","$root/engine/FSD/Source","$root/engine/FSD/Config" -Destination $build -Recurse -Force
$project = Join-Path $build 'FSD.uproject'
$engine = Join-Path $EngineRoot 'Engine'
$editor = Join-Path $engine 'Binaries/Win64/UE4Editor-Cmd.exe'
$unrealPak = Join-Path $engine 'Binaries/Win64/UnrealPak.exe'
$common = @($project, '-unattended', '-nullrhi', '-nosplash', '-nosound', '-nocrashreports', '-DDC=NoShared')

# Keep the logs for each stage and surface compiler or cooker failures.
function Invoke-Stage([string]$Tool, [string]$Name, [string[]]$Arguments) {
    $log = Join-Path $run "$Name.log"
    & $Tool @Arguments *> $log
    if ($LASTEXITCODE) {
        Get-Content -LiteralPath $log -Tail 55 | Write-Host
        throw "Blip asset stage $Name failed. See $log."
    }
}

Get-Process -Name 'FSD*','UE4*','Unreal*','CrashReport*','ShaderCompileWorker','AutomationTool' -ErrorAction SilentlyContinue |
    Select-Object Id,Name,StartTime,Path | ConvertTo-Json | Set-Content "$run/before.json"
Write-Host "Blip asset evidence: $run"
Invoke-Stage (Join-Path $engine 'Build/BatchFiles/Build.bat') 'build' @('FSDEditor','Win64','Development',"-Project=$project",'-WaitMutex')
$authorArgs = if ($Adaptive) { $common + '-Adaptive' } else { $common }
Invoke-Stage $editor 'author' ($authorArgs + @('-run=BlipAuthor',"-abslog=$run/author-engine.log"))
Invoke-Stage $editor 'cook' ($common + @('-run=Cook','-TargetPlatform=WindowsNoEditor',"-CookDir=$build/Content/EnemyBlips",
    "-OutputDir=$run/Cooked",'-NoDefaultMaps','-NoGameAlwaysCook','-unversioned',"-abslog=$run/cook-engine.log"))
if (Select-String -LiteralPath "$run/cook.log" -Pattern 'Failed to compile Material|valid ShaderMap' -Quiet) {
    throw "Invalid material in $run/cook.log"
}
$cooked = Join-Path $run 'Cooked/FSD'
$response = Join-Path $run 'pak-response.txt'
$owned = 'InitCave','SM_Hive','SM_Swarm','M_Treasure','M_Hoarder','M_Survey','SM_Loot','SM_Gold','SM_Hoarder','SM_Prospector','M_Boss','M_TinyRed','M_TinyOrange','SM_Infector','SM_Ceiling','M_Red','SM_Blip','M_Orange','M_Purple','M_LargeRed','M_LargeOrange','SM_Small','SM_Large','SM_Boss','SM_Fixed','SM_Air','SM_TinyAir','SM_HeavyAir'
$files = @(Get-ChildItem -LiteralPath "$cooked/Content/EnemyBlips" -File | Where-Object BaseName -in $owned | Sort-Object Name)
if (@($files | Where-Object Extension -eq '.uasset').Count -ne $owned.Count) { throw 'Missing a cooked scanner blip package.' }
if (Get-ChildItem -LiteralPath "$cooked/Content" -Filter 'ShaderArchive-FSD-*.ushaderbytecode' -File) {
    throw 'The cooker emitted a project-wide material shader library. Check the inline shader packaging configuration.'
}
# Package only owned assets so the Pak cannot shadow the game's shared AssetRegistry.bin.
$lines = $files | ForEach-Object { '"{0}" "../../../FSD/Content/EnemyBlips/{1}"' -f $_.FullName,$_.Name }
$lines | Set-Content -LiteralPath $response -Encoding utf8NoBOM
$pak = Join-Path $run 'EnemyBlips_P.pak'
Invoke-Stage $unrealPak 'pack' @($pak,"-Create=$response",'-abslog=NUL')
Invoke-Stage $unrealPak 'verify' @($pak,'-Verify','-abslog=NUL')
Invoke-Stage $unrealPak 'list' @($pak,'-List','-abslog=NUL')
if (!(Select-String -LiteralPath "$run/verify.log" -SimpleMatch 'healthy, 56 files checked' -Quiet)) {
    throw 'Expected exactly twenty-eight cooked asset pairs.'
}
$listing = Get-Content "$run/list.log" -Raw
if (!$listing.Contains('Mount point ../../../FSD/Content/EnemyBlips/')) { throw 'Incorrect mount point.' }
foreach ($asset in $owned) {
    foreach ($ext in '.uasset','.uexp') {
        if (!$listing.Contains('"' + $asset + $ext + '"')) { throw "Missing $asset$ext" }
    }
}
$output = Join-Path $dist 'EnemyBlips_P.pak'
Copy-Item -LiteralPath $pak -Destination $output -Force
Get-FileHash -LiteralPath $output -Algorithm SHA256

$file = if ($Adaptive) { 'EnemyBlips-0.8.1-Adaptive.zip' } else { 'EnemyBlips-0.8.1.zip' }
$zip = Join-Path $dist $file
Compress-Archive -LiteralPath $output -DestinationPath $zip -Force
Get-FileHash -LiteralPath $zip -Algorithm SHA256
