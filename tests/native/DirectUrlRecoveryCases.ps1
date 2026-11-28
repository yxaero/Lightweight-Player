# Generated-HTTP observations using the ordinary URL field and playback canvas.
if(!('DirectUrlRecoveryLoopback' -as [type])){Add-Type -Path (Join-Path $PSScriptRoot 'DirectUrlRecoveryLoopback.cs')}
$recoveryMovie=Join-Path $run 'recoverable-generated.mp4'
[IO.File]::Copy($urlMovie,$recoveryMovie)
# Append a normal top-level 256 KiB free box. All sample offsets, frame times and
# reference pixels stay identical, and the first complete download buffer is observable.
$padding=New-Object byte[] 262144
$padding[1]=4
[Text.Encoding]::ASCII.GetBytes('free').CopyTo($padding,4)
$out=[IO.File]::Open($recoveryMovie,[IO.FileMode]::Append,[IO.FileAccess]::Write,[IO.FileShare]::None)
try{$out.Write($padding,0,$padding.Length)}finally{$out.Dispose()}
$recoveryHash=(Get-FileHash -LiteralPath $recoveryMovie).Hash
$recoveryStamp=(Get-Item -LiteralPath $recoveryMovie).LastWriteTimeUtc.Ticks
$recoveryTag='validator-'+[Guid]::NewGuid().ToString('N')
$report.recoveryInputs=[ordered]@{sha256=$recoveryHash;length=(Get-Item -LiteralPath $recoveryMovie).Length;referenceSha256=$report.urlInputs.secondReferenceHash;prefix=[DirectUrlRecoveryLoopback]::Prefix}
function RecoveryFiles {return [IO.Directory]::GetFiles($script:recoveryTemp,'LightweightPlayer-URL-*.mp4')}
function RecoveryStage([switch]$Digest){
    $files=@(RecoveryFiles)
    if($files.Count -ne 1){return $null}
    $sharing=[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
    $file=[IO.File]::Open($files[0],[IO.FileMode]::Open,[IO.FileAccess]::Read,$sharing)
    try{
        if(!$Digest){return $file.Length}
        $sha=[Security.Cryptography.SHA256]::Create()
        try{return [BitConverter]::ToString($sha.ComputeHash($file)).Replace('-','')}finally{$sha.Dispose()}
    }finally{$file.Dispose()}
}
function RecoveryClean {WaitFor {@(RecoveryFiles).Count -eq 0} 'A canceled or closed recovery retained a staging file.' 7000}
function RecoveryPrivate([string]$value){return (UrlSecretFree $value) -and !$value.Contains($recoveryTag)}
function BeginPrefix([string]$label){
    UrlOpen
    UrlSubmit (UrlAddress $label) -Keyboard
    try{
        WaitFor {$server.Get($label,1).Held -and (RecoveryStage) -eq [DirectUrlRecoveryLoopback]::Prefix} 'The generated prefix was not received into the single held file.'
    }catch{
        $status=if(UrlPanel){[DirectUrlWindows]::Text($window,$proc.Id,2402)}else{'Panel closed'}
        $cleared=(UrlPanel) -and [DirectUrlWindows]::Text($window,$proc.Id,2401).Length -eq 0
        if(!(RecoveryPrivate $status)){$status='Sensitive status'}
        UrlRecord ([ordered]@{case=$urlCase;initialStatus=$status;editorCleared=$cleared;requestsBeforeTimeout=$server.Total;stageLength=(RecoveryStage)})
        throw
    }
    $initial=$server.Get($label,1)
    UrlAssert ($initial.TargetMatched -and $initial.HeadersMatched -and $initial.PrivateHeadersAbsent) 'Initial GET used an unexpected request target or headers.'
}
function SeeRange([string]$label){
    WaitFor {$server.Get($label,2).Held} 'The server received no valid conditional range GET after the generated connection break.' 4200
    $first=$server.Get($label,1);$second=$server.Get($label,2)
    UrlAssert ($first.EndedMs -gt 0 -and $second.BeganMs -gt $first.EndedMs -and $second.TargetMatched -and $second.HeadersMatched -and $second.PrivateHeadersAbsent) 'The conditional range, validator, target or positive backoff did not match.'
}
function RecoveryRun([string]$urlCase,[scriptblock]$body){
    if($urlCase -cnotin $Only.Split(',')){return}
    $script:recoveryTemp=(New-Item -ItemType Directory -Path (Join-Path $run ($urlCase+'-temp'))).FullName
    $sentinel=Join-Path $script:recoveryTemp 'sentinel.txt'
    [IO.File]::WriteAllText($sentinel,'unrelated generated file')
    $sentinelHash=(Get-FileHash -LiteralPath $sentinel).Hash
    try{
        RunCase $urlCase {
            $server=[DirectUrlRecoveryLoopback]::new($recoveryMovie,$urlScope,$urlSecret,$recoveryTag)
            try{
                & $body
                UrlAssert ((Get-FileHash -LiteralPath $sentinel).Hash -ceq $sentinelHash) 'Recovery changed an unrelated temporary sentinel.'
            }finally{
                UrlRecord ([ordered]@{case=$urlCase;requests=$server.Total;observed=$server.Snapshot()})
                $server.Dispose()
            }
        }
    }finally{$script:recoveryTemp=$null}
}
RecoveryRun 'RECOVER-PLAY' {
    BeginPrefix 'play.mp4'
    $server.Release('play.mp4',1)
    SeeRange 'play.mp4'
    UrlAssert (UrlPanel) 'The player closed its address panel before the remainder arrived.'
    $pending=[DirectUrlWindows]::Text($window,$proc.Id,2402)
    UrlAssert ((RecoveryPrivate $pending) -and [DirectUrlWindows]::Enabled($window,$proc.Id,2)) 'The held range was not cancelable with safe status.'
    UrlAssert (@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0) 'A playback child opened before recovery completed.'
    $server.Release('play.mp4',2)
    UrlLoaded
    $staged=RecoveryStage -Digest
    UrlAssert ($staged -ceq $recoveryHash -and $server.Total -eq 2) 'The published file differs from the original generated MP4 or another request was made.'
    $name=[IO.Path]::GetFileName(@(RecoveryFiles)[0])
    UrlAssert (RecoveryPrivate $name) 'The temporary filename disclosed submitted information.'
    Key 0x49 1
    WaitFor {[InspectorWindows]::Text($window,$proc.Id).Length -gt 0} 'The recovered file had no inspector.'
    UrlAssert (RecoveryPrivate ([InspectorWindows]::Text($window,$proc.Id))) 'Recovered file diagnostics disclosed submitted information.'
    Key 0x1b
    $children=@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id))
    UrlAssert ($children.Count -gt 0) 'No actual renderer could be observed for the completed file.'
    foreach($child in $children){
        $info=Get-CimInstance -ClassName Win32_Process -Filter ('ProcessId = '+$child+' AND ParentProcessId = '+$proc.Id)
        UrlAssert ($info -and $info.CommandLine -and (RecoveryPrivate $info.CommandLine)) 'Renderer command line was unavailable or exposed submitted data.'
    }
    $server.Dispose()
    UrlPlayPictures $urlPalette $report.urlInputs.secondReferenceHash
    $proc.Refresh()
    UrlAssert (RecoveryPrivate $proc.MainWindowTitle) 'Recovery exposed submitted data in the player title.'
    Key 0x57 3;RecoveryClean;CloseOwned
    $checked=0
    if(Test-Path -LiteralPath $urlProfile){
        foreach($item in Get-ChildItem -LiteralPath $urlProfile -File -Recurse){
            UrlAssert ($item.Length -le 8388608 -and (RecoveryPrivate $item.Name)) 'A disposable settings file was unexpected.'
            $bytes=[IO.File]::ReadAllBytes($item.FullName)
            foreach($encoding in @([Text.Encoding]::UTF8,[Text.Encoding]::Unicode)){
                UrlAssert (RecoveryPrivate ($encoding.GetString($bytes))) 'Recovered source data was persisted in the disposable profile.'
            }
            $checked++
        }
    }
    UrlRecord ([ordered]@{case=$urlCase;stagedSha256=$staged;pendingStatus=$pending;examinedChildren=$children.Count;examinedProfileFiles=$checked;serverStoppedBeforeSeek=$true})
}
RecoveryRun 'RECOVER-REJECT' {
    foreach($label in 'weak.mp4','changed.mp4','wrong-start.mp4','ignored.mp4','redirect.mp4'){
        $before=$server.Total
        BeginPrefix $label
        $prior=[DirectUrlWindows]::Text($window,$proc.Id,2402)
        $server.Release($label,1)
        UrlError '(?i)(MP4|incomplete|download|changed|recover|resume|range|connect|redirect)' $prior 6500
        UrlAssert (RecoveryPrivate $script:urlLastError) 'A recovery error exposed the validator.'
        $expected=if($label -eq 'weak.mp4'){1}else{2}
        UrlAssert ($server.Total-$before -eq $expected -and $server.Get('target.mp4',1).Attempt -eq 0) 'A recovery failure retried an ineligible resource or followed a redirect.'
        if($expected -eq 2){
            $retry=$server.Get($label,2)
            UrlAssert ($retry.HeadersMatched -and $retry.TargetMatched -and $retry.PrivateHeadersAbsent) 'A rejected range used unexpected request headers.'
        }
        UrlAssert (@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0) 'An unsupported range result launched the renderer.'
        UrlCancel;RecoveryClean
    }
    OpenFile $controlMovie 'Generated frame identity control';StableStart;PressStep 0
}
RecoveryRun 'RECOVER-LIFETIME' {
    BeginPrefix 'cancel.mp4'
    $server.Release('cancel.mp4',1)
    $latest=[ordered]@{value=''}
    WaitFor {
        $latest.value=[DirectUrlWindows]::Text($window,$proc.Id,2402)
        $latest.value -match '(?i)(reconnect|retry|resum)'
    } 'The URL panel never reported bounded recovery.' 3000
    UrlAssert ((RecoveryPrivate $latest.value) -and $server.Total -eq 1) 'The configured backoff ended before UI cancellation could be observed.'
    [DirectUrlWindows]::Click($window,$proc.Id,2)
    WaitFor {!(UrlPanel)} 'Cancel did not end recovery.'
    Start-Sleep -Milliseconds 1100
    UrlAssert ($server.Total -eq 1) 'Cancel during reconnect backoff made a late request.'
    RecoveryClean
    foreach($label in 'replace.mp4','close.mp4','exit.mp4'){
        BeginPrefix $label
        $server.Release($label,1);SeeRange $label
        if($label -eq 'replace.mp4'){OpenFile $controlMovie 'Generated frame identity control';StableStart}
        elseif($label -eq 'close.mp4'){Key 0x57 3}
        else{CloseOwned}
        WaitFor {$server.Get($label,2).PeerClosed} 'A canceled recovery request remained open.'
        $server.Release($label,2)
        RecoveryClean
        if($label -eq 'replace.mp4'){PressStep 0}
        if($label -eq 'close.mp4'){OpenFile $controlMovie 'Generated frame identity control';StableStart}
    }
    Start-Sleep -Milliseconds 1100
    UrlAssert ($server.Total -eq 7) 'A stale recovery attempted an extra request.'
    UrlRecord ([ordered]@{case=$urlCase;backoffStatus=$latest.value;canceledBeforeSecondGet=$true})
}
RecoveryRun 'RECOVER-TIME' {
    $watch=[Diagnostics.Stopwatch]::StartNew()
    BeginPrefix 'deadline.mp4'
    Start-Sleep -Milliseconds 5500
    $server.Release('deadline.mp4',1);SeeRange 'deadline.mp4'
    $prior=[DirectUrlWindows]::Text($window,$proc.Id,2402)
    UrlError '(?i)(time|deadline|too long)' $prior 28000
    $seconds=$watch.Elapsed.TotalSeconds
    UrlAssert ($seconds -ge 28 -and $seconds -le 32 -and $server.Total -eq 2) 'A held follow-up exceeded or prematurely ended the original operation deadline.'
    WaitFor {$server.Get('deadline.mp4',2).PeerClosed} 'A timed-out recovery left the partial response connected.'
    UrlAssert (RecoveryPrivate $script:urlLastError) 'Timeout exposed sensitive input.'
    RecoveryClean
    UrlRecord ([ordered]@{case=$urlCase;elapsedSeconds=$seconds;heldInitialMs=5500;stagedPrefix=[DirectUrlRecoveryLoopback]::Prefix})
}
if((Get-FileHash -LiteralPath $recoveryMovie).Hash -cne $recoveryHash -or (Get-Item -LiteralPath $recoveryMovie).LastWriteTimeUtc.Ticks -ne $recoveryStamp){throw 'The generated recovery fixture changed.'}
$report.recoverySourceUnchanged=$true
