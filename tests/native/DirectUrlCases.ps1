# Normal Win32 URL UI against generated media on private IPv4 loopback listeners.
if(!$VideoOnlyControl){throw 'Direct URL observations require the video-only generated control.'}
$urlRoot=Split-Path -Parent $exe
$urlMarker=Join-Path $urlRoot 'resume-observer.profile'
if((Split-Path -Leaf $exe) -cne 'resume-ui-observer.exe' -or !(Test-Path -LiteralPath $urlMarker -PathType Leaf)){throw 'Stage the ordinary player with the disposable settings resolver first.'}
$urlIdentity=[IO.File]::ReadAllText($urlMarker)|ConvertFrom-Json
if($urlIdentity.observer -cne $report.playerSha256 -or $urlIdentity.provider -cne (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash){throw 'The staged player identity or its settings resolver changed.'}
foreach($class in 'DirectUrlLoopback','DirectUrlWindows','CaptionGuidanceWindows','InspectorWindows'){
    if(!($class -as [type])){Add-Type -Path (Join-Path $PSScriptRoot ($class+'.cs')) -ReferencedAssemblies System.Drawing.dll}
}
$report.urlPlayer=$urlIdentity.player
$report.urlSettingsResolver=$urlIdentity.provider
$report.urlObserved=[Collections.Generic.List[object]]::new()
$report.urlLimits=@('Clipboard paste and IME were not exercised on the shared desktop.','IPv4 loopback HTTP only. TLS, all-process socket auditing and other protocols need separate evidence.','No real media, credentials or external services.')
$report.urlExpectedCaps=[ordered]@{bytes=67108864;wholeOperationSeconds=30;integrationGraceSeconds=2}
$urlScope='fixture-'+[Guid]::NewGuid().ToString('N')
$urlSecret='probe-'+[Guid]::NewGuid().ToString('N')
$urlProfile=Join-Path $urlRoot 'isolated-resume-profile'
$urlMovie=Join-Path $run 'different-url-pictures.mp4'
$urlRgb=Join-Path $run 'different-url-palette.rgb'
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$controlMovie,'-vf','negate','-an','-fps_mode','passthrough','-enc_time_base:v','demux','-c:v','libx264','-threads','2','-pix_fmt','yuv420p','-metadata',('title=Generated '+$urlScope+' '+$urlSecret),$urlMovie))
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$urlMovie,'-map','0:v:0','-vf','scale=1:1:flags=area:in_color_matrix=bt601','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$urlRgb))
$urlPalette=[IO.File]::ReadAllBytes($urlRgb)
$urlPts=(Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_frames','-show_entries','frame=pts_time','-of','json',$urlMovie)|ConvertFrom-Json).frames
if(($frames.pts_time -join ',') -cne ($urlPts.pts_time -join ',') -or $urlPalette.Length -ne 3*$frames.Count){throw 'The independently decoded generated URL reference timeline changed.'}
for($i=0;$i -lt $frames.Count;$i++){
    $rgb=[BitConverter]::ToString($urlPalette,3*$i,3).Replace('-','')
    if([RangeReviewWindows]::Identify($rgb,$urlPalette) -ne $i){throw 'The generated remote fixture has indistinct frames.'}
}
$report.urlInputs=[ordered]@{firstHash=$report.videoOnly.sha256;secondHash=(Get-FileHash $urlMovie).Hash;secondLastWrite=(Get-Item $urlMovie).LastWriteTimeUtc.Ticks;secondBytes=(Get-Item $urlMovie).Length;secondReferenceHash=(Get-FileHash $urlRgb).Hash;matchingTimestamps=$frames.Count}
function UrlAssert([bool]$ok,[string]$message){if(!$ok){throw $message}}
function UrlRecord($entry){$report.urlObserved.Add($entry)}
function UrlSecretFree([string]$text){return !$text.Contains($urlSecret) -and !$text.Contains($urlScope) -and $text -notmatch '(?i)https?://127\.0\.0\.1'}
function UrlAddress([string]$label){return ('http://127.0.0.1:'+$server.Port+'/'+$urlScope+'/'+$label+'?signature='+$urlSecret)}
function UrlPanel {return [DirectUrlWindows]::Panel($window,$proc.Id) -ne [IntPtr]::Zero}
function UrlStage {
    return @([IO.Directory]::GetFiles([IO.Path]::GetTempPath(),'LightweightPlayer-URL-*.mp4',[IO.SearchOption]::TopDirectoryOnly)|Where-Object {!$urlExisting.Contains($_)})
}
function UrlObserveCleanup {
    WaitFor {@(UrlStage).Count -eq 0} 'The generated session left a temporary URL body behind.' 6500
}
function UrlOpen([switch]$Pointer){
    if($Pointer){
        Focus;[CaptionGuidanceWindows]::Click($window,$proc.Id,$true)
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Player menu did not open.'
        if(![FolderNavigationMenu]::Read($proc.Id,433)){
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Open')} 'Open submenu unavailable.'
            WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,433)} 'The menu lacked the Open URL command.'
        }
        $entry=[FolderNavigationMenu]::Read($proc.Id,433)
        UrlAssert ($entry.Enabled -and $entry.Text -match 'Open URL') 'The expected Open URL menu item was unavailable.'
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,433,$true)} 'Could not select the actual Open URL item.'
    }else{Key 0x55 1}
    WaitFor {UrlPanel} 'The in-canvas Open URL panel did not appear.'
    UrlAssert ([DirectUrlWindows]::Bounded($window,$proc.Id)) 'The URL panel exceeded the player canvas.'
    WaitFor {[DirectUrlWindows]::EditFocused($window,$proc.Id)} 'The URL field did not receive keyboard focus.'
}
function UrlSubmit([string]$address,[switch]$Keyboard){
    [DirectUrlWindows]::Fill($window,$proc.Id,$address)
    if($Keyboard){[DirectUrlWindows]::Click($window,$proc.Id,2401);Key 0x0d}
    else{[DirectUrlWindows]::Click($window,$proc.Id,1)}
}
function UrlCancel{
    Key 0x1b
    WaitFor {!(UrlPanel)} 'Escape did not close the pending URL panel.'
}
function UrlLoaded {
    WaitFor {$proc.Refresh();$proc.MainWindowTitle.Contains('Network video') -and !(UrlPanel)} 'A completed direct file did not open as Network video.' 8500
    UrlAssert (UrlSecretFree $proc.MainWindowTitle) 'The submitted URL leaked into the main title.'
}
function UrlPlayPictures([byte[]]$reference,[string]$referenceHash){
    $oldPalette=$script:palette
    $script:palette=$reference
    try{
        StableStart
        Key 0x20
        WaitFor {(Picture) -ge 2} 'The remote video did not show advancing independently identifiable frames.' 3200
        Key 0x20
        WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'} 'Remote playback did not pause.'
        $arrived=Picture;ExpectPicture $arrived
        [void](SeekBetween .70)
        WaitFor {(Picture) -ge 13 -and (Picture) -le 18} 'Completed direct file seek did not show the expected later scene.' 3700
        $later=Picture;ExpectPicture $later
        UrlAssert ($later -gt $arrived) 'The sought remote scene did not move beyond the earlier picture.'
        UrlRecord ([ordered]@{case=$urlCase;firstObserved=$arrived;seekObserved=$later;seekPts=$frames[$later].pts_time;referenceSha256=$referenceHash})
    }finally{$script:palette=$oldPalette}
}
function UrlError([string]$pattern,[string]$prior,[int]$timeout=4000){
    $script:urlLastError=''
    WaitFor {
        if($urlCase -eq 'DIRECT-BOUNDS'){
            [long]$bytes=0
            foreach($file in @(UrlStage)){$item=[IO.FileInfo]::new($file);if($item.Exists){$bytes+=$item.Length}}
            $urlMetrics.peakObservedStagedBytes=[Math]::Max($urlMetrics.peakObservedStagedBytes,$bytes)
            $urlMetrics.stagingSamples++
        }
        if(!(UrlPanel)){return $false}
        $value=[DirectUrlWindows]::Text($window,$proc.Id,2402)
        if($value -match $pattern -and $value -cne $prior -and [DirectUrlWindows]::EditFocused($window,$proc.Id)){$script:urlLastError=$value;return $true}
        return $false
    } 'The URL panel did not present a relevant, usable failure.' $timeout
    UrlAssert (UrlSecretFree $script:urlLastError) 'The status exposed the submitted URL or a synthetic secret.'
    UrlRecord ([ordered]@{case=$urlCase;status=$script:urlLastError})
}
function UrlRun([string]$urlCase,[scriptblock]$urlBody){
    RunCase $urlCase {
        $urlMetrics=[ordered]@{peakObservedStagedBytes=[long]0;stagingSamples=0}
        $urlExisting=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach($present in [IO.Directory]::GetFiles([IO.Path]::GetTempPath(),'LightweightPlayer-URL-*.mp4')){[void]$urlExisting.Add($present)}
        $server=[DirectUrlLoopback]::new($controlMovie,$urlMovie)
        try{& $urlBody}
        finally{
            UrlRecord ([ordered]@{case=$urlCase;loopbackCounts=$server.Snapshot();requests=$server.Total;staging=$urlMetrics})
            $server.Dispose()
        }
    }
}
UrlRun 'DIRECT-ENTRY' {
    PressStep 0;PressStep 1
    $rail=[PlayerReviewWindows]::Position($window,$proc.Id)
    UrlOpen -Pointer
    $copy=[DirectUrlWindows]::PanelCopy($window,$proc.Id)
    UrlAssert ($copy -match '(?i)MP4' -and $copy -match '(?i)HTTP' -and $copy -match '(?i)download' -and $copy -match '(?i)(before|then|complet|entire|full)') 'Pre-submit guidance omitted the direct file or completed download behavior.'
    [DirectUrlWindows]::Fill($window,$proc.Id,(UrlAddress 'held.mp4'))
    [DirectUrlWindows]::Click($window,$proc.Id,2403)
    WaitFor {[DirectUrlWindows]::Text($window,$proc.Id,2401) -ceq ''} 'Clear did not empty URL entry.'
    UrlAssert (![DirectUrlWindows]::Enabled($window,$proc.Id,1)) 'A blank URL could still be submitted.'
    [DirectUrlWindows]::Click($window,$proc.Id,2401)
    $expected=''
    foreach($code in 0x41,0x49,0x4a,0x20){
        Key $code
        $expected+=([char]$code).ToString()
        try{WaitFor {[DirectUrlWindows]::Text($window,$proc.Id,2401) -ieq $expected} ('The URL field did not receive key '+$code) 1200}
        finally{
            $value=[DirectUrlWindows]::Text($window,$proc.Id,2401)
            UrlRecord ([ordered]@{case=$urlCase;typedKey=$code;observedCharacters=@($value.ToCharArray()|ForEach-Object {[int]$_});editFocused=[DirectUrlWindows]::EditFocused($window,$proc.Id)})
        }
    }
    Key 0x41 1;Key 0x08
    WaitFor {[DirectUrlWindows]::Text($window,$proc.Id,2401) -ceq ''} 'Select all and Backspace failed in URL entry.'
    UrlCancel;ExpectPicture 2
    UrlAssert ((Label) -ceq 'Seek' -and [PlayerReviewWindows]::Position($window,$proc.Id) -eq $rail -and [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ceq 'Play') 'Editing a URL changed the source transport or frame marks.'
    UrlOpen;[DirectUrlWindows]::Fill($window,$proc.Id,(UrlAddress 'first.mp4'));[DirectUrlWindows]::Click($window,$proc.Id,2)
    WaitFor {!(UrlPanel)} 'Cancel button did not dismiss URL entry.'
    Start-Sleep -Milliseconds 250
    UrlAssert ($server.Total -eq 0) 'The listener saw a request for an unsubmitted URL.'
    UrlRecord ([ordered]@{case=$urlCase;disclosure=$copy;entryRequests=$server.Total;pausedFrame=2})
}
UrlRun 'DIRECT-HTTP' {
    PressStep 0;PressStep 1
    UrlOpen;UrlSubmit (UrlAddress 'held.mp4') -Keyboard
    WaitFor {$server.Get('held.mp4').Sent -eq 96} 'The controlled incomplete HTTP body was not reached.'
    UrlAssert (UrlPanel) 'The entry closed before the complete response arrived.'
    $heldFirst=[RangeReviewWindows]::Identify([SeekPreviewWindows]::Color($window,$proc.Id,$false),$urlPalette)
    Start-Sleep -Milliseconds 520
    $heldNext=[RangeReviewWindows]::Identify([SeekPreviewWindows]::Color($window,$proc.Id,$false),$urlPalette)
    UrlAssert (!($heldFirst -ge 0 -and $heldNext -gt $heldFirst)) 'The held response appeared to present advancing remote pictures.'
    $pending=[DirectUrlWindows]::Text($window,$proc.Id,2402)
    UrlAssert ($pending -match '(?i)(download|receiv|open|connect|load|fetch)' -and (UrlSecretFree $pending)) 'The pending transfer did not expose safe feedback.'
    $server.Release('held.mp4');UrlLoaded
    UrlAssert ($server.Get('held.mp4').Finished -eq 1 -and $server.Get('held.mp4').Sent -eq $report.urlInputs.secondBytes) 'The successful server response did not deliver precisely the generated file.'
    UrlPlayPictures $urlPalette $report.urlInputs.secondReferenceHash
    UrlOpen;UrlSubmit (UrlAddress 'first.mp4');UrlLoaded
    WaitFor {$server.Get('first.mp4').Finished -eq 1} 'A second explicit direct file was not delivered.'
    UrlAssert ($server.Total -eq 2) 'Playback contacted an extra resource.'
    $server.Dispose()
    UrlPlayPictures $palette $report.fixture.referenceSha256
    Key 0x57 3;WaitFor {$proc.Refresh();!$proc.MainWindowTitle.Contains('Network video')} 'Closing the remote source failed.'
    UrlObserveCleanup
}
UrlRun 'DIRECT-REJECT' {
    foreach($bad in @('http://',('http://user:'+$urlSecret+'@127.0.0.1:'+$server.Port+'/first.mp4'),('ftp://127.0.0.1:'+$server.Port+'/first.mp4'),(UrlAddress 'list.m3u8'),(UrlAddress 'page.html'),$controlMovie)){
        UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402);UrlSubmit $bad
        UrlError '(?i)(invalid|valid|only|require|direct|support|HTTP|URL|credential|format|MP4)' $prior
        UrlCancel
    }
    UrlAssert ($server.Total -eq 0) 'An input recognizable as unsupported made a request.'
    foreach($bad in 'reject403.mp4','missing.mp4','html.mp4','playlist.mp4','short.mp4','invalid.mp4','empty.mp4'){
        UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402);UrlSubmit (UrlAddress $bad)
        UrlError '(?i)(forbidden|denied|403|not found|404|failed|incomplete|complete|support|empty|valid|media|MP4|format|read|response)' $prior
        UrlAssert ($server.Get($bad).Requests -eq 1) 'The error was not attributable to its requested endpoint.'
        UrlCancel;UrlObserveCleanup
    }
    UrlAssert ($server.Get('target.mp4').Requests -eq 0) 'An unsupported response caused a secondary fetch.'
    $stoppedAddress=UrlAddress 'first.mp4';$server.Dispose()
    UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402);UrlSubmit $stoppedAddress
    UrlError '(?i)(connect|refused|unavailable|could not download)' $prior 32000
    UrlCancel
    OpenFile $controlMovie 'Generated frame identity control';StableStart;PressStep 0
}
UrlRun 'DIRECT-REDIRECT' {
    UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402);UrlSubmit (UrlAddress 'redirect.mp4')
    UrlError '(?i)(redirect|moved|location)' $prior
    UrlAssert ($server.Get('redirect.mp4').Requests -eq 1 -and $server.Get('target.mp4').Requests -eq 0 -and $server.Total -eq 1) 'A redirect silently contacted another resource.'
    UrlCancel;UrlObserveCleanup
}
UrlRun 'DIRECT-BOUNDS' {
    UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402);UrlSubmit (UrlAddress 'large.mp4')
    UrlError '(?i)(large|size|MiB|limit)' $prior
    UrlAssert ($server.Get('large.mp4').Requests -eq 1 -and $server.Get('large.mp4').Sent -eq 0) 'Declared over-limit length unexpectedly streamed a body.'
    UrlCancel;UrlObserveCleanup
    UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402);UrlSubmit (UrlAddress 'unknown.mp4')
    $cap=[long]$report.urlExpectedCaps.bytes
    $live=[ordered]@{file=$null}
    try{
        WaitFor {
            if(!$live.file){
                $files=@(UrlStage)
                if($files.Count -ne 1){return $false}
                $share=[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
                $live.file=[IO.File]::Open($files[0],[IO.FileMode]::Open,[IO.FileAccess]::Read,$share)
            }
            $length=$live.file.Length
            $urlMetrics.peakObservedStagedBytes=[Math]::Max($urlMetrics.peakObservedStagedBytes,$length)
            $urlMetrics.stagingSamples++
            return $server.Get('unknown.mp4').Sent -eq $cap -and $length -eq $cap
        } 'The unknown-length generated body did not reach the 64 MiB boundary on disk.' 19000
        $atBoundary=$live.file.Length
        $server.Release('unknown.mp4')
        UrlError '(?i)(large|size|MiB|limit)' $prior
        $finalLength=$live.file.Length
        $sent=$server.Get('unknown.mp4').Sent
        UrlAssert ($sent -eq $cap+1 -and $atBoundary -eq $cap -and $finalLength -eq $cap -and $urlMetrics.peakObservedStagedBytes -le $cap) 'An unknown-length response crossed the staging byte cap or its extra byte was not sent.'
        UrlRecord ([ordered]@{case=$urlCase;lengthHeaderPresent=$false;serverSentBytes=$sent;stagedBeforeExtra=$atBoundary;stagedAfterError=$finalLength})
    }finally{if($live.file){$live.file.Dispose()}}
    UrlCancel;UrlObserveCleanup
    UrlOpen;$prior=[DirectUrlWindows]::Text($window,$proc.Id,2402)
    $duration=[Diagnostics.Stopwatch]::StartNew();UrlSubmit (UrlAddress 'stall.mp4')
    WaitFor {$server.Get('stall.mp4').Sent -eq 96} 'The slow response did not start.'
    UrlError '(?i)(time|deadline|too long)' $prior 32000
    $elapsed=$duration.Elapsed.TotalSeconds
    UrlAssert ($elapsed -le 32.0) 'The complete operation exceeded the declared 30 s cap plus 2 s reporting tolerance.'
    WaitFor {$server.Get('stall.mp4').PeerClosed -eq 1} 'The expired client connection remained open.'
    UrlRecord ([ordered]@{case=$urlCase;wholeSeconds=$elapsed;stalledBytes=$server.Get('stall.mp4').Sent})
    UrlCancel;UrlObserveCleanup
}
UrlRun 'DIRECT-CANCEL' {
    PressStep 0;PressStep 1
    UrlOpen;UrlSubmit (UrlAddress 'cancel.mp4')
    WaitFor {$server.Get('cancel.mp4').Sent -eq 96} 'Cancel control body was not pending.'
    UrlCancel
    WaitFor {$server.Get('cancel.mp4').PeerClosed -eq 1} 'Escape did not close the held response.'
    $server.Release('cancel.mp4');UrlObserveCleanup
    OpenFile $controlMovie 'Generated frame identity control';StableStart;PressStep 0
    UrlOpen;UrlSubmit (UrlAddress 'replace.mp4')
    WaitFor {$server.Get('replace.mp4').Sent -eq 96} 'Replacement control body was not pending.'
    UrlSubmit (UrlAddress 'second.mp4')
    WaitFor {$server.Get('replace.mp4').PeerClosed -eq 1} 'Replacement did not cancel the pending source.'
    $server.Release('replace.mp4');UrlLoaded;UrlPlayPictures $urlPalette $report.urlInputs.secondReferenceHash
    UrlOpen;UrlSubmit (UrlAddress 'local.mp4')
    WaitFor {$server.Get('local.mp4').Sent -eq 96} 'Local replacement control body was not pending.'
    OpenFile $controlMovie 'Generated frame identity control';StableStart
    WaitFor {$server.Get('local.mp4').PeerClosed -eq 1} 'Opening a local file left the previous remote transfer active.'
    $server.Release('local.mp4');PressStep 0;UrlObserveCleanup
    UrlOpen;UrlSubmit (UrlAddress 'close.mp4')
    WaitFor {$server.Get('close.mp4').Sent -eq 96} 'Close control body was not pending.'
    Key 0x57 3
    WaitFor {$server.Get('close.mp4').PeerClosed -eq 1} 'Closing the source left a transfer active.'
    $server.Release('close.mp4');UrlObserveCleanup
    OpenFile $controlMovie 'Generated frame identity control';StableStart
    UrlOpen;UrlSubmit (UrlAddress 'exit.mp4')
    WaitFor {$server.Get('exit.mp4').Sent -eq 96} 'Exit control body was not pending.'
    CloseOwned
    WaitFor {$server.Get('exit.mp4').PeerClosed -eq 1} 'Player exit left a transfer active.'
    UrlObserveCleanup
}
UrlRun 'DIRECT-PRIVACY' {
    UrlOpen;UrlSubmit (UrlAddress 'second.mp4');UrlLoaded
    UrlAssert (@(UrlStage).Count -eq 1) 'The completed URL source lacked a uniquely attributable temporary file.'
    $staged=@(UrlStage)[0]
    UrlAssert ((UrlSecretFree $staged) -and [IO.Path]::GetFileName($staged) -match '^LightweightPlayer-URL-.+\.mp4$') 'The temporary filename disclosed URL data.'
    Key 0x49 1
    WaitFor {[InspectorWindows]::Text($window,$proc.Id).Length -gt 0} 'Technical information did not open for the remote file.'
    UrlAssert (UrlSecretFree ([InspectorWindows]::Text($window,$proc.Id))) 'The technical inspector disclosed URL data.'
    Key 0x1b
    $children=@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id))
    UrlAssert ($children.Count -gt 0) 'A playback child was not observable.'
    foreach($child in $children){
        $info=Get-CimInstance -ClassName Win32_Process -Filter ('ProcessId = '+$child+' AND ParentProcessId = '+$proc.Id)
        UrlAssert ($null -ne $info -and $info.CommandLine -and (UrlSecretFree $info.CommandLine)) 'A playback command line was unreadable or disclosed the submitted URL.'
    }
    Key 0x57 3;UrlObserveCleanup;CloseOwned
    $checked=0
    if(Test-Path -LiteralPath $urlProfile -PathType Container){
        foreach($item in Get-ChildItem -LiteralPath $urlProfile -File -Recurse){
            UrlAssert ($item.Length -le 8388608 -and (UrlSecretFree $item.Name)) 'Unexpected disposable profile file or sensitive filename.'
            $bytes=[IO.File]::ReadAllBytes($item.FullName)
            foreach($encoding in @([Text.Encoding]::UTF8,[Text.Encoding]::Unicode)){UrlAssert (UrlSecretFree ($encoding.GetString($bytes))) 'A disposable settings or history file retained URL data.'}
            $checked++
        }
    }
    $count=$server.Total;Launch;ExpectPicture 0;Start-Sleep -Milliseconds 300
    UrlAssert ($server.Total -eq $count) 'Local startup re-fetched an earlier URL.'
    UrlRecord ([ordered]@{case=$urlCase;observedPlaybackChildren=$children.Count;examinedDisposableFiles=$checked;monitoredRequestsAfterLocalReopen=$server.Total-$count})
}
if((Get-FileHash $urlMovie).Hash -cne $report.urlInputs.secondHash -or (Get-Item $urlMovie).LastWriteTimeUtc.Ticks -ne $report.urlInputs.secondLastWrite){throw 'The generated direct URL source changed.'}
$report.urlGeneratedSourceUnchanged=$true
