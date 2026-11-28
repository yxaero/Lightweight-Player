# Loopback response stays open after a known partial sample. The RGB and time
# witnesses come from the complete, independently decoded generated source.
if(!('DirectUrlRecoveryLoopback' -as [type])){Add-Type -Path (Join-Path $PSScriptRoot 'DirectUrlRecoveryLoopback.cs')}
$progressMovie=Join-Path $run 'held-tail.mp4'
$progressRgb=Join-Path $run 'held-tail-colors.rgb'
$source='testsrc2=s=640x360:r=2:d=12'
for($n=0;$n -lt 24;$n++){
    $id=(11*$n+17)%27
    $color='{0:X2}{1:X2}{2:X2}' -f [int](35+($id%3)*91),[int](35+([Math]::Floor($id/3)%3)*91),[int](35+[Math]::Floor($id/9)*91)
    $source+=",drawbox=x=iw/10:y=ih/10:w=iw*0.8:h=ih*0.8:color=0x${color}:t=fill:enable='eq(n,$n)'"
}
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$source,'-an','-c:v','libx264','-threads','2','-pix_fmt','yuv420p','-profile:v','baseline','-crf','12','-x264-params','bframes=0:scenecut=0:keyint=2:min-keyint=2:open-gop=0','-colorspace','bt470bg','-color_primaries','bt709','-color_trc','bt709','-color_range','tv','-use_editlist','0','-movflags','+faststart',$progressMovie))
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$progressMovie,'-vf','crop=iw/4:ih/4,scale=1:1:flags=area:in_color_matrix=bt601','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$progressRgb))
$progressPalette=[IO.File]::ReadAllBytes($progressRgb)
$packets=@((Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v','-show_packets','-show_entries','packet=pos,size,pts_time,dts_time','-of','json',$progressMovie)|ConvertFrom-Json).packets)
UrlAssert ($packets.Count -eq 24 -and $progressPalette.Length -eq 72) 'The generated source lacked its intended palette or timeline.'
for($n=0;$n -lt 24;$n++){
    $rgb=[BitConverter]::ToString($progressPalette,3*$n,3).Replace('-','')
    UrlAssert ([RangeReviewWindows]::Identify($rgb,$progressPalette) -eq $n -and [double]::Parse($packets[$n].pts_time,$clockFormat) -eq .5*$n -and $packets[$n].pts_time -eq $packets[$n].dts_time) 'The generated pixel family or CFR packet timing was ambiguous.'
}
$progressPrefix=[int]$packets[15].pos+[int][Math]::Floor(([int]$packets[15].size)/2)
$progressHash=(Get-FileHash -LiteralPath $progressMovie).Hash
$progressStamp=(Get-Item -LiteralPath $progressMovie).LastWriteTimeUtc.Ticks
$progressTag='validator-'+[Guid]::NewGuid().ToString('N')
$report.progressiveInputs=[ordered]@{sha256=$progressHash;sourceLength=(Get-Item -LiteralPath $progressMovie).Length;durationSeconds=12;referenceSha256=(Get-FileHash -LiteralPath $progressRgb).Hash;partialSampleIndex=15;initialBytes=$progressPrefix}
function ProgressFiles {return [IO.Directory]::GetFiles($script:recoveryTemp,'*.mp4')}
function ProgressClean {WaitFor {@(ProgressFiles).Count -eq 0} 'An owned progressive source or prefix survived cleanup.' 7000}
function ProgressPrivate([string]$value){return (UrlSecretFree $value) -and !$value.Contains($progressTag)}
function AssertHeld([string]$label){
    $r=$server.Get($label,1)
    UrlAssert ($r.Held -and $r.Sent -eq $heldBytes -and $r.EndedMs -eq 0 -and $r.TargetMatched -and $r.PrivateHeadersAbsent -and $r.HeadersMatched) 'The origin did not withhold the expected tail on the initial GET.'
}
function ProgressOpen([string]$label,[switch]$Off,[switch]$Pending){
    UrlOpen
    UrlAssert (![DirectUrlWindows]::Checked($window,$proc.Id,2405)) 'A new URL panel did not default to complete-download playback.'
    if(!$Off){
        [DirectUrlWindows]::Click($window,$proc.Id,2405)
        WaitFor {[DirectUrlWindows]::Checked($window,$proc.Id,2405)} 'The early-playback option could not be selected.'
    }
    UrlSubmit (UrlAddress $label) -Keyboard
    WaitFor {$server.Get($label,1).Held} 'The generated origin did not reach the prefix boundary.'
    AssertHeld $label
    if(!$Off -and !$Pending){
        WaitFor {$proc.Refresh();$proc.MainWindowTitle.Contains('Network video') -and !(UrlPanel) -and (Picture) -ge 0} 'No real generated network picture appeared before the tail was released.' 8500
        AssertHeld $label
    }
}
function ProgressComplete([string]$label){
    $server.Release($label,1)
    WaitFor {$server.Get($label,1).Sent -eq $servedLength} 'The origin failed to deliver the remainder.'
    WaitFor {
        foreach($item in @(ProgressFiles)){
            if((Get-Item -LiteralPath $item).Length -eq $servedLength){return $true}
        }
        return $false
    } 'The complete stream did not reach local staging.'
}
function ProgressFrontier {
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    $status=[ordered]@{value=''}
    WaitFor {
        $status.value=Label
        return $status.value -match '(?i)(availab|buffered).{0,100}\d+:\d{2}'
    } 'No public control exposed the available time interval.' 3000
    UrlAssert (ProgressPrivate $status.value) 'The available-interval feedback contained private source data.'
    $match=[regex]::Match($status.value,'(?i)(?:available|buffered)[^\d]{1,40}(?<minutes>\d+):(?<seconds>\d{2}(?:\.\d+)?)')
    UrlAssert $match.Success 'The reported availability contained no readable end time.'
    return 60*[int]$match.Groups['minutes'].Value+[double]::Parse($match.Groups['seconds'].Value,$clockFormat)
}
function ProgressRun([string]$urlCase,[scriptblock]$action){
    if($urlCase -cnotin $Only.Split(',')){return}
    $script:recoveryTemp=(New-Item -ItemType Directory -Path (Join-Path $run ($urlCase+'-temp'))).FullName
    $sentinel=Join-Path $script:recoveryTemp 'unrelated-sentinel.txt'
    [IO.File]::WriteAllText($sentinel,'generated unrelated sentinel')
    $sentinelHash=(Get-FileHash -LiteralPath $sentinel).Hash
    try{
        RunCase $urlCase {
            $heldBytes=$progressPrefix
            $servedLength=$report.progressiveInputs.sourceLength
            $server=[DirectUrlRecoveryLoopback]::new($progressMovie,$urlScope,$urlSecret,$progressTag,$progressPrefix,$true)
            $ordinaryPalette=$script:palette
            $script:palette=$progressPalette
            try{& $action}
            finally{
                $script:palette=$ordinaryPalette
                UrlRecord ([ordered]@{case=$urlCase;requests=$server.Total;observed=$server.Snapshot()})
                $server.Dispose()
                UrlAssert ((Get-FileHash -LiteralPath $sentinel).Hash -ceq $sentinelHash) 'The unrelated sentinel changed.'
            }
        }
    }finally{$script:recoveryTemp=$null}
}
ProgressRun 'PROGRESS-OFF' {
    ProgressOpen 'play.mp4' -Off
    Start-Sleep -Milliseconds 1200
    AssertHeld 'play.mp4'
    UrlAssert ((UrlPanel) -and @([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0) 'Default playback opened the renderer before body completion.'
    ProgressComplete 'play.mp4';UrlLoaded;StableStart
    Key 0x57 3;ProgressClean
}
ProgressRun 'PROGRESS-START' {
    ProgressOpen 'play.mp4';StableStart
    Key 0x20
    WaitFor {(Picture) -in 1,2,3,4,5} 'The held transfer showed no motion within its available pictures.'
    $seen=Picture
    AssertHeld 'play.mp4'
    UrlAssert ($server.Total -eq 1) 'Early playback issued an additional GET.'
    UrlRecord ([ordered]@{case=$urlCase;initialFrame=0;laterFrame=$seen;whileTailHeld=$true})
    Key 0x57 3;ProgressClean
}
ProgressRun 'PROGRESS-SEEK' {
    ProgressOpen 'play.mp4';StableStart
    $front=ProgressFrontier
    UrlAssert ($front -ge 1 -and $front -lt 7.5) 'The advertised frontier excluded the tested seek or included the partial sample.'
    Key 0x27 2;ExpectPicture 2
    AssertHeld 'play.mp4'
    Key 0x27 1
    Start-Sleep -Milliseconds 400
    $bounded=Picture
    UrlAssert ($bounded -ge 0 -and .5*$bounded -le $front -and $server.Total -eq 1) 'A seek beyond the available media opened another request or showed an unavailable sample.'
    AssertHeld 'play.mp4'
    UrlRecord ([ordered]@{case=$urlCase;seekToSeconds=1;availableThroughSeconds=$front;seenFrame=2;afterBeyondFrontierFrame=$bounded})
    Key 0x57 3;ProgressClean
}
ProgressRun 'PROGRESS-FINISH' {
    ProgressOpen 'play.mp4';StableStart
    Key 0x27 2;ExpectPicture 2
    ProgressComplete 'play.mp4'
    WaitFor {
        $status=[DirectUrlWindows]::VisibleLabels($window,$proc.Id)+' '+(Label)
        return $status -notmatch '(?i)(availab|buffered).{0,100}\d+:\d{2}' -and (Picture) -eq 2 -and [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'
    } 'Completion lost the paused position or kept advertising partial availability.' 7000
    ExpectPicture 2
    WaitFor {[PlayerReviewWindows]::Position($window,$proc.Id) -in (82..84)} 'The paused 1-second picture was not at its expected position on the 12-second timeline.'
    [void](SeekBetween .85)
    WaitFor {(Picture) -in 19,20,21} 'Seeking beyond the original prefix did not show the expected late picture.'
    $late=Picture
    Key 0x20
    WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Replay'} 'The completed representation did not reach normal final EOF.' 5500
    UrlAssert ($server.Total -eq 1) 'Promotion fetched the same representation more than once.'
    UrlRecord ([ordered]@{case=$urlCase;pausedFrame=2;referenceDurationSeconds=12;timelineAtOneSecondPerThousand=83;lateFrame=$late;finalReplay=$true})
    Key 0x57 3;ProgressClean
    ProgressOpen 'close.mp4';StableStart
    Key 0x20
    WaitFor {(Label) -match '(?i)waiting.*download'} 'A playing partial at its last sample did not report waiting for the tail.' 8500
    $front=Picture
    UrlAssert ($front -ge 1 -and $front -lt 15 -and [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ne 'Replay') 'The held frontier was treated as final EOF or showed an unavailable picture.'
    AssertHeld 'close.mp4'
    ProgressComplete 'close.mp4'
    WaitFor {(Picture) -gt $front} 'The arriving full representation did not resume the playing source.' 6500
    UrlRecord ([ordered]@{case=$urlCase;waitingFrame=$front;advancedAfterRelease=$true})
    Key 0x57 3;ProgressClean
}
ProgressRun 'PROGRESS-ADMIT' {
    foreach($kind in 'initialization','late-moov','unknown-length'){
        $server.Dispose()
        $fixture=if($kind -eq 'late-moov'){$urlMovie}else{$progressMovie}
        $servedLength=(Get-Item -LiteralPath $fixture).Length
        $heldBytes=if($kind -eq 'initialization'){48}elseif($kind -eq 'late-moov'){[int][Math]::Floor($servedLength/2)}else{$progressPrefix}
        $label=if($kind -eq 'unknown-length'){'unknown-length.mp4'}else{'play.mp4'}
        $server=[DirectUrlRecoveryLoopback]::new($fixture,$urlScope,$urlSecret,$progressTag,$heldBytes,$true)
        try{
            ProgressOpen $label -Pending
            Start-Sleep -Milliseconds 700
            AssertHeld $label
            UrlAssert ((UrlPanel) -and @([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0) 'The player presented an ineligible or incompletely initialized prefix.'
            ProgressComplete $label;UrlLoaded
            if($kind -eq 'late-moov'){$script:palette=$urlPalette}
            StableStart
            $script:palette=$progressPalette
            UrlRecord ([ordered]@{case=$urlCase;condition=$kind;observedWithoutEarlyPicture=$true;completedPicture=0;requests=$server.Total})
            Key 0x57 3;ProgressClean
        }finally{$server.Dispose()}
    }
}
ProgressRun 'PROGRESS-LIFETIME' {
    foreach($label in 'cancel.mp4','replace.mp4','close.mp4','changed.mp4','exit.mp4'){
        ProgressOpen $label;StableStart;AssertHeld $label
        switch($label){
            'cancel.mp4' {UrlOpen;[DirectUrlWindows]::Click($window,$proc.Id,2);WaitFor {!(UrlPanel)} 'Cancel left the URL panel open.'}
            'replace.mp4' {OpenFile $controlMovie 'Generated frame identity control'}
            'close.mp4' {Key 0x57 3}
            'changed.mp4' {
                $server.Release($label,1)
                WaitFor {$server.Get($label,2).HeadersMatched -and $server.Get($label,2).EndedMs -gt 0} 'An interrupted prefix did not perform the conditional range validation.'
                WaitFor {@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0} 'A failed continuity check retained the interrupted renderer.' 5000
                UrlAssert ($server.Get($label,2).PrivateHeadersAbsent -and $server.Get($label,2).TargetMatched) 'The follow-up request did not preserve source identity or privacy.'
            }
            'exit.mp4' {CloseOwned}
        }
        if($label -ne 'changed.mp4'){
            WaitFor {$server.Get($label,1).PeerClosed} 'A canceled early-playback request remained connected.'
            $server.Release($label,1)
        }
        ProgressClean
        if($label -ne 'exit.mp4'){
            if($label -ne 'replace.mp4'){OpenFile $controlMovie 'Generated frame identity control'}
            $script:palette=$ordinaryPalette
            StableStart;PressStep 0
            $script:palette=$progressPalette
        }
    }
    Start-Sleep -Milliseconds 900
    UrlAssert ($server.Total -eq 6) 'A stale early-playback generation made an unexpected request.'
}
ProgressRun 'PROGRESS-PRIVACY' {
    ProgressOpen 'play.mp4'
    $children=@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id))
    UrlAssert ($children.Count -gt 0) 'No renderer process was available for the held transfer.'
    foreach($pidValue in $children){
        $info=Get-CimInstance -ClassName Win32_Process -Filter ('ProcessId = '+$pidValue+' AND ParentProcessId = '+$proc.Id)
        UrlAssert ($info -and $info.CommandLine -and (ProgressPrivate $info.CommandLine)) 'The held renderer arguments were unavailable or exposed source data.'
    }
    Key 0x49 1
    WaitFor {[InspectorWindows]::Text($window,$proc.Id).Length -gt 0} 'The early source had no readable diagnostics.'
    UrlAssert (ProgressPrivate ([InspectorWindows]::Text($window,$proc.Id))) 'Early diagnostics exposed source data.'
    Key 0x1b
    $proc.Refresh()
    UrlAssert (ProgressPrivate $proc.MainWindowTitle) 'The source title exposed private data.'
    foreach($file in @(ProgressFiles)){UrlAssert (ProgressPrivate ([IO.Path]::GetFileName($file))) 'Owned temporary names exposed source data.'}
    AssertHeld 'play.mp4';CloseOwned;ProgressClean
    $checked=0
    if(Test-Path -LiteralPath $urlProfile){
        foreach($item in Get-ChildItem -LiteralPath $urlProfile -Recurse -File){
            UrlAssert ($item.Length -le 8388608 -and (ProgressPrivate $item.Name)) 'A disposable profile item was unexpected.'
            $bytes=[IO.File]::ReadAllBytes($item.FullName)
            foreach($encoding in @([Text.Encoding]::UTF8,[Text.Encoding]::Unicode)){UrlAssert (ProgressPrivate ($encoding.GetString($bytes))) 'A disposable profile item exposed source data.'}
            $checked++
        }
    }
    UrlRecord ([ordered]@{case=$urlCase;examinedChildren=$children.Count;examinedProfileFiles=$checked})
}
if((Get-FileHash -LiteralPath $progressMovie).Hash -cne $progressHash -or (Get-Item -LiteralPath $progressMovie).LastWriteTimeUtc.Ticks -ne $progressStamp){throw 'The independent generated progressive source changed.'}
$report.progressiveSourceUnchanged=$true
