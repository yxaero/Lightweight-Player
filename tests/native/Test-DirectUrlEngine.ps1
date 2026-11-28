#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'direct-engine'
$tools=Open-Phase0Tools $BinDirectory
$cases=[Collections.Generic.List[object]]::new()
$report=[ordered]@{
    status='NOT_TESTED'; scope='Actual Engine, hidden Win32 video host, generated loopback, isolated settings and temp.'
    utc=[DateTime]::UtcNow.ToString('o'); windows=[Environment]::OSVersion.Version.ToString()
    runner=(Get-FileHash -LiteralPath $PSCommandPath).Hash
    contract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-DIRECT-URL.md')).Hash
    observerSource=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'test_player_direct_url_engine.cpp')).Hash
    listenerSource=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'DirectUrlLoopback.cs')).Hash
    cases=$cases
}
function Need([bool]$ok,[string]$message){if(!$ok){throw $message}}
function Signal([string]$path){[IO.File]::WriteAllText($path,'')}
function Run-Phase([string]$phase,[string]$endpoint) {
    $work=(New-Item -ItemType Directory -Path (Join-Path $run $phase)).FullName
    $temp=(New-Item -ItemType Directory -Path (Join-Path $work 'temp')).FullName
    $profile=(New-Item -ItemType Directory -Path (Join-Path $work 'profile')).FullName
    Signal (Join-Path $work 'direct-engine.fixture')
    $sentinel=Join-Path $temp 'keep.txt'
    [IO.File]::WriteAllText($sentinel,'unrelated temporary sentinel')
    $sentinelHash=(Get-FileHash -LiteralPath $sentinel).Hash
    $local=Join-Path $work 'local.mp4'
    [IO.File]::Copy($fixture,$local)
    $stamp=(Get-Item -LiteralPath $local).LastWriteTimeUtc.Ticks
    $server=[DirectUrlLoopback]::new($fixture,$fixture)
    $stopped=$false
    $entry=[ordered]@{phase=$phase;status='NOT_TESTED'}
    $cases.Add($entry)
    $psi=[Diagnostics.ProcessStartInfo]::new($observer,"$phase $($server.Port)")
    $psi.UseShellExecute=$false
    $psi.CreateNoWindow=$true
    $psi.WorkingDirectory=$work
    $psi.RedirectStandardError=$true
    $psi.RedirectStandardOutput=$true
    $psi.EnvironmentVariables['TMP']=$temp
    $psi.EnvironmentVariables['TEMP']=$temp
    $proc=$null
    $complete=$phase -in 'play','replace-complete','exit-complete'
    try {
        $proc=[Diagnostics.Process]::Start($psi)
        $started=[Diagnostics.Stopwatch]::StartNew()
        $signalled=$false
        while(!$proc.HasExited -and $started.Elapsed.TotalSeconds -lt 27){
            if(!$signalled -and $phase -in 'stop','replace','exit' -and $server.Get($endpoint).Sent -ge 96){
                Signal (Join-Path $work 'server-ready.signal')
                $signalled=$true
            }
            if(!$stopped -and $complete -and [IO.File]::Exists((Join-Path $work 'playback-ready.signal'))){
                $held=@(Get-ChildItem -LiteralPath $temp -File -Force -Filter 'LightweightPlayer-URL-*.mp4')
                $entry.stagedDuringPlayback=$held.Count
                Need ($held.Count -eq 1) 'Staged file missing during playback.'
                # Directory entries can retain their creation length until a writable handle closes.
                $live=[IO.File]::Open($held[0].FullName,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
                try {
                    $entry.completeBytesDuringPlayback=$live.Length
                    $entry.stagedDigestDuringPlayback=(Get-FileHash -InputStream $live).Hash
                } finally {$live.Dispose()}
                Need ($entry.completeBytesDuringPlayback -eq (Get-Item -LiteralPath $fixture).Length -and $entry.stagedDigestDuringPlayback -ceq $report.fixture) 'Live staged bytes did not match the served fixture.'
                Need ($held[0].Name -notmatch 'first|synthetic|token') 'A submitted path or query entered the staging name.'
                $server.Dispose()
                $stopped=$true
                Signal (Join-Path $work 'server-stopped.signal')
            }
            if(!$signalled -and $complete -and [IO.File]::Exists((Join-Path $work 'source-replaced.signal'))){
                $remaining=@(Get-ChildItem -LiteralPath $temp -File -Force -Filter 'LightweightPlayer-URL-*.mp4')
                if(!$remaining.Count){
                    $entry.releasedBeforeProcessExit=$true
                    Signal (Join-Path $work 'cleanup-seen.signal')
                    $signalled=$true
                }
            }
            Start-Sleep -Milliseconds 20
        }
        Need $proc.HasExited 'Engine host exceeded its wall deadline.'
        $entry.output=$proc.StandardOutput.ReadToEnd().Trim()
        $entry.error=$proc.StandardError.ReadToEnd().Trim()
        $entry.exitCode=$proc.ExitCode
        $entry.elapsedMs=$started.ElapsedMilliseconds
        Need ($proc.ExitCode -eq 0) 'A checked engine state failed.'
        if($phase -in 'stop','replace','exit'){
            $wait=[Diagnostics.Stopwatch]::StartNew()
            while($server.Get($endpoint).PeerClosed -lt 1 -and $wait.ElapsedMilliseconds -lt 2000){Start-Sleep -Milliseconds 20}
            Need ($server.Get($endpoint).PeerClosed -eq 1) 'Server did not observe pending transfer disconnect.'
        }
        $entry.monitoredRequests=$server.Total
        $entry.endpoints=@($server.Snapshot())
        Need ($server.Total -eq [int]($phase -ne 'local')) 'Unexpected request count.'
        $stageLeft=@(Get-ChildItem -LiteralPath $temp -File -Force -Filter 'LightweightPlayer-URL-*.mp4')
        $entry.stagedAfterExit=$stageLeft.Count
        Need ($stageLeft.Count -eq 0 -and (Get-FileHash -LiteralPath $sentinel).Hash -ceq $sentinelHash) 'Owned staging cleanup or unrelated sentinel failed.'
        $store=Join-Path $profile 'resume.json'
        if($phase -eq 'play'){
            $json=Get-Content -LiteralPath $store -Raw
            $data=$json | ConvertFrom-Json
            $entry.resumeEntries=@($data.positions).Count
            Need ($data.enabled -and $entry.resumeEntries -eq 0 -and $json -notmatch 'http|synthetic|token|first\.mp4') 'Network source entered disposable playback history.'
        } else {
            Need (![IO.File]::Exists($store)) 'Fresh default profile unexpectedly acquired history.'
        }
        Need ((Get-FileHash -LiteralPath $local).Hash -ceq $report.fixture -and (Get-Item -LiteralPath $local).LastWriteTimeUtc.Ticks -eq $stamp) 'Local source changed.'
        $entry.status='PASS'
        Write-Host "$phase PASS"
    } catch {$entry.status='FAIL';$entry.failure=$_.Exception.GetBaseException().Message;throw}
    finally {
        if($proc){if(!$proc.HasExited){$proc.Kill();[void]$proc.WaitForExit(3000)};$proc.Dispose()}
        if(!$stopped){$server.Dispose()}
    }
}
try {
    $build=(Get-Phase0LocalItem $BuildDirectory -Directory).FullName
    $ship=(Get-Phase0LocalItem $Executable).FullName
    $report.shipping=(Get-FileHash -LiteralPath $ship).Hash
    Need ($report.shipping -ceq (Get-FileHash -LiteralPath (Join-Path $build 'Lightweight Player.exe')).Hash) 'Shipping candidate and engine host build differ.'
    $stock=(Get-Phase0LocalItem (Join-Path (Split-Path -Parent $ship) 'runtime/mpv.exe')).FullName
    $report.runtime=(Get-FileHash -LiteralPath $stock).Hash
    $lock=Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') -Raw | ConvertFrom-Json
    Need ($report.runtime -ceq $lock.exeSha256) 'Unexpected runtime.'
    $stage=(New-Item -ItemType Directory -Path (Join-Path $run 'stage')).FullName
    $runtime=(New-Item -ItemType Directory -Path (Join-Path $stage 'runtime')).FullName
    $observer=Join-Path $stage 'direct-engine.exe'
    [IO.File]::Copy((Join-Path $build 'test_player_direct_url_engine.exe'),$observer)
    [IO.File]::Copy($stock,(Join-Path $runtime 'mpv.exe'))
    $report.observer=(Get-FileHash -LiteralPath $observer).Hash
    $fixture=Join-Path $run 'generated.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','testsrc2=s=192x108:r=10:d=8','-an','-c:v','libx264','-threads','2','-g','10','-pix_fmt','yuv420p','-metadata','title=generated source title privacy canary','-movflags','+faststart',$fixture))
    $report.fixture=(Get-FileHash -LiteralPath $fixture).Hash
    if (!('DirectUrlLoopback' -as [type])){Add-Type -Path (Join-Path $PSScriptRoot 'DirectUrlLoopback.cs')}
    Run-Phase local ''
    Run-Phase replace 'replace.mp4'
    Run-Phase stop 'close.mp4'
    Run-Phase exit 'exit.mp4'
    Run-Phase play 'first.mp4'
    Run-Phase replace-complete 'first.mp4'
    Run-Phase exit-complete 'first.mp4'
    $report.status='PASS'
} catch {$report.status='FAIL';throw}
finally {
    foreach($tool in $tools.Values){$tool.Dispose()}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
