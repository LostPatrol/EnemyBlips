# Run only from the workspace root. During defeat cycling, the result screen
# can require more than the first confirmation handled by Start-Test.
param([ValidateSet('client','both','hostonly')][string]$Case='client',[switch]$Check)
$ErrorActionPreference='Stop'
$test="$PSScriptRoot/$Case.json"
& ./tools/DRGTestKit/Start-Test.ps1 -Scenario $test -Check | Out-Null
if($Check){Write-Output "Checked $test";return}
Get-Process FSD*,UE4*,Unreal*,Shader*,CrashReport*,lobby_connect* -ea 0|Select-Object Id,Path,StartTime
$job=$null
if($Case -eq 'client'){
$job=Start-ThreadJob -ArgumentList $PWD.Path,$PID -ScriptBlock {
 param($root,$owner)
 Set-Location $root
 . ./tools/DRGTestKit/launcher/Window.ps1
 Initialize-TestWindow
 $start=(Get-Date).AddSeconds(-8)
 $runs="agent/codex/EnemyBlips/DRGTestKit"
 $sent=@{}
 while((Get-Date) -lt $start.AddMinutes(16)){
   Start-Sleep -Milliseconds 500
   if(!$folder){
    foreach($s in Get-ChildItem "$runs/*/session.json"){
      if($s.LastWriteTime -lt $start){continue}
      $cfg=Get-Content $s.FullName -Raw|ConvertFrom-Json
      if($cfg.Owner -eq $owner){$folder=$s.DirectoryName;break}
    }
    continue
   }
   if(Test-Path "$folder/result.json"){return}
   foreach($req in Get-ChildItem "$folder/*-Host-*.request.txt"){
    if((Get-Content $req.FullName -Raw) -notmatch '"code":32'){continue}
    $round=[int]$req.Name.Split('-')[0]
    $log="$($cfg.Lab)/Host/FSD/Binaries/Win64/ue4ss/UE4SS.log"
    if(Select-String -Path $log -Pattern ('\[DTK\] rig .*"round":'+($round+1)+',') -Quiet -ea 0){continue}
    foreach($delay in 7,15,26){
     $key="$round-$delay"
     if($sent[$key] -or ((Get-Date)-$req.LastWriteTime).TotalSeconds -lt $delay){continue}
     $sent[$key]=$true
     foreach($proc in (Get-Content "$folder/processes.jsonl"|ConvertFrom-Json)){
      $p=Get-Process -Id $proc.Id -ea 0
      if(!$p -or $p.Path -notmatch 'FSD-Win64' -or [math]::Abs(($p.StartTime-[datetime]$proc.StartTime).TotalSeconds) -gt 1){continue}
      $role=if($p.Path -match 'Guest'){'Guest'}else{'Host'}
      if($p.Path -ne [IO.Path]::GetFullPath("$($cfg.Lab)/$role/FSD/Binaries/Win64/FSD-Win64-Shipping.exe")){continue}
      if(Select-String -Path "$($cfg.Lab)/$role/FSD/Binaries/Win64/ue4ss/UE4SS.log" -Pattern ('\[DTK\] rig .*"round":'+($round+1)+',') -Quiet -ea 0){continue}
      Invoke-TestWindow $p -Key 32 -Duration 440
      "$key $role" |Add-Content "$folder/continue.log"
     }
    }
   }
 }
}
}
try{
 & ./tools/DRGTestKit/Start-Test.ps1 -Scenario $test -WaitSeconds 300 -Timeout 920
}finally{
 if($job){
    Stop-Job $job
    Receive-Job $job
    Remove-Job $job
 }
}
