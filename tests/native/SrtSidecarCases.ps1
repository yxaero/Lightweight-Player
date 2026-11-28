# Generated subtitle and video inputs for Test-LocalPresentedRange.ps1.
if(!$VideoOnlyControl){throw 'Sidecar observations require the generated video-only original.'}
$scene='review.'+[char]0x6d77+' '+[char]0x03a9+'.cut'
$firstDir=[IO.Directory]::CreateDirectory((Join-Path $run 'first pair')).FullName
$secondDir=[IO.Directory]::CreateDirectory((Join-Path $run 'second pair')).FullName
$paired=Join-Path $firstDir ($scene+'.mp4')
$sibling=[IO.Path]::ChangeExtension($paired,'.srt')
$replacement=Join-Path $secondDir ($scene+'.mp4')
$nearMiss=Join-Path $secondDir ($scene+'.eng.srt')
$missing=Join-Path $secondDir 'missing.mp4'
$invalid=Join-Path $secondDir 'invalid.mp4'
$invalidSrt=[IO.Path]::ChangeExtension($invalid,'.srt')
$oversize=Join-Path $secondDir 'too large.mp4'
$largeSrt=[IO.Path]::ChangeExtension($oversize,'.srt')
$unreadable=Join-Path $secondDir 'locked.mp4'
$lockedSrt=[IO.Path]::ChangeExtension($unreadable,'.srt')
$embedded=Join-Path $secondDir 'embedded.mp4'
$embeddedSrt=[IO.Path]::ChangeExtension($embedded,'.srt')
$manual=Join-Path $firstDir 'manual independent.srt'
$withTrack=Join-Path $firstDir 'generated embedded track.srt'
$utf8=[Text.UTF8Encoding]::new($false)
$wide="1`r`n00:00:00,000 --> 00:00:03,000`r`n"+(('MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM') -join "`r`n")+"`r`n"
$narrow=$wide.Replace('MMMMMMMMMMMMMMMM','III')
foreach($path in $sibling,$embeddedSrt,$largeSrt,$lockedSrt){[IO.File]::WriteAllText($path,$wide,$utf8)}
$largeHandle=[IO.File]::OpenWrite($largeSrt)
try {$largeHandle.SetLength(4*1024*1024+1)} finally {$largeHandle.Dispose()}
foreach($path in $manual,$nearMiss,$withTrack){[IO.File]::WriteAllText($path,$narrow,$utf8)}
function MakeSidecarMovie([string]$output,[string]$title,[string]$subtitle) {
    $argsList=@('-nostdin','-v','error','-n','-i',$controlMovie)
    if($subtitle){$argsList+=@('-i',$subtitle,'-map','0:v:0','-map','1:s:0','-c:s','mov_text','-disposition:s:0','default','-metadata:s:s:0','title=Generated embedded narrow cue')}
    else{$argsList+=@('-map','0:v:0')}
    $argsList+=@('-c:v','copy','-metadata',('title='+$title),$output)
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $argsList)
}
MakeSidecarMovie $paired 'Generated frame identity control - matched pair' ''
MakeSidecarMovie $replacement 'Generated second pair' ''
MakeSidecarMovie $missing 'Generated missing sibling' ''
MakeSidecarMovie $invalid 'Generated directory sibling' ''
MakeSidecarMovie $oversize 'Generated oversized sibling' ''
MakeSidecarMovie $unreadable 'Generated unavailable sibling' ''
MakeSidecarMovie $embedded 'Generated embedded precedence' $withTrack
[void][IO.Directory]::CreateDirectory($invalidSrt)
$paths=@($paired,$sibling,$replacement,$nearMiss,$missing,$invalid,$embedded,$embeddedSrt,$manual,$withTrack,$oversize,$largeSrt,$unreadable,$lockedSrt)
$digests=@($paths | ForEach-Object {(Get-FileHash -LiteralPath $_).Hash})
$report.sidecarSources=[ordered]@{labels=@('pairedVideo','pairedSrt','replacementVideo','nearMissSrt','missingVideo','invalidVideo','embeddedVideo','embeddedSibling','manualSrt','embeddedSourceSrt','oversizedVideo','oversizedSrt','unreadableVideo','lockedSrt');sha256=$digests}
$report.sidecarVisual=[Collections.Generic.List[object]]::new()
function OpenSubtitleGroup([string]$name,[int]$activeItem) {
    if([FolderNavigationMenu]::Read($proc.Id,$activeItem)){return}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$name)} ("The $name group is absent.")
    try { WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$activeItem)} 'Hover has not opened the group yet.' 850 }
    catch {
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,$name)} ("Could not click the $name group.")
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$activeItem)} ("The $name group did not expose its controls.")
    }
}
function TrackMenu([int]$expectedCount,[int]$expectedSelected,[int]$select=-1) {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    try {
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'The player menu was unavailable.'
        OpenSubtitleGroup 'Subtitles' 362
        $group=[FolderNavigationMenu]::ReadLabel($proc.Id,'Track')
        if(!$group){if($expectedCount -eq 0){return};throw "Expected $expectedCount subtitle tracks but the Track submenu is absent."}
        OpenSubtitleGroup 'Track' 1000
        $selected=-1; $labels=@()
        for($i=0;$i -lt 8;$i++){
            $row=[FolderNavigationMenu]::Read($proc.Id,1000+$i)
            if(!$row){break}
            $labels+=$row.Text
            if($row.Checked){$selected=$i}
        }
        $report.sidecarVisual.Add([ordered]@{action='track menu';labels=$labels;selected=$selected})
        if($labels.Count-1 -ne $expectedCount -or $selected -ne $expectedSelected){throw "Expected $expectedCount subtitle tracks, selected $expectedSelected; observed $($labels.Count-1), selected $selected."}
        if($select -ge 0){
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,1000+$select,$true)} 'Could not click the required track.'
            WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The track selection was not committed by the native popup.'
            Start-Sleep -Milliseconds 250
        }
    } finally {
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The menu did not dismiss.'
    }
}
function CueInk([string]$stage) {
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    Start-Sleep -Milliseconds 190
    $ink=[FolderNavigationMenu]::SubtitleInk($window,$proc.Id)
    $report.sidecarVisual.Add([ordered]@{action=$stage;whiteSamples=$ink;frame=(Picture)})
    return $ink
}
function SameInputs {
    for($i=0;$i -lt $paths.Count;$i++){if((Get-FileHash -LiteralPath $paths[$i]).Hash -cne $digests[$i]){throw 'Generated source or subtitle changed.'}}
}
function ManualSubtitle([string]$path) {
    Key 0x54 3
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Manual subtitle chooser unavailable.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Start-Sleep -Milliseconds 160
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$path)
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'Manual subtitle chooser stayed open.'
    Focus; Start-Sleep -Milliseconds 350
}
RunCase 'SIDECAR-REFERENCE' {
    TrackMenu 0 0
    $blank=CueInk 'bare reference'
    ManualSubtitle $manual
    TrackMenu 1 1
    $thin=CueInk 'manual narrow reference'
    ManualSubtitle $sibling
    TrackMenu 2 2
    $thick=CueInk 'manual wide reference'
    if($thin -lt $blank+8 -or $thick -lt $thin+30){throw "Manual visual references did not separate: blank=$blank, narrow=$thin, wide=$thick."}
    SameInputs
}
RunCase 'SIDECAR-MATCH' {
    CloseOwned
    $original=$script:controlMovie
    try {$script:controlMovie=$paired; Launch} finally {$script:controlMovie=$original}
    Start-Sleep -Milliseconds 300
    TrackMenu 1 1
    $on=CueInk 'matched launcher at cue start'
    TrackMenu 1 1 0
    $off=CueInk 'same original with None'
    TrackMenu 1 0 1
    $again=CueInk 'matched track reselected'
    Key 0x27
    WaitFor {(Picture) -gt 7} 'Could not seek past generated cue.'
    $past=CueInk 'after cue ends'
    if($on -lt $off+30 -or $again -lt $off+30 -or $past -gt $off+5){throw "Matched subtitle pixels disagree with the clean reference: on=$on, off=$off, restored=$again, past=$past."}
    SameInputs
}
RunCase 'SIDECAR-PRECEDENCE' {
    OpenFile $embedded 'Generated embedded precedence'
    StableStart; Start-Sleep -Milliseconds 300
    TrackMenu 2 1
    $embeddedInk=CueInk 'selected embedded narrow cue'
    TrackMenu 2 1 2
    $externalInk=CueInk 'selected exact wide sidecar'
    TrackMenu 2 2 0
    $clean=CueInk 'None on dual-track movie'
    TrackMenu 2 0
    if($embeddedInk -lt $clean+8 -or $externalInk -lt $embeddedInk+30){throw "Embedded and alternate cues were not distinct from clean ($embeddedInk, $externalInk, $clean)."}
    SameInputs
}
RunCase 'SIDECAR-SOURCE' {
    OpenFile $paired 'matched pair'
    StableStart; Start-Sleep -Milliseconds 350; TrackMenu 1 1
    OpenFile $replacement 'Generated second pair'
    StableStart; Start-Sleep -Milliseconds 350; TrackMenu 0 0
    $blank=CueInk 'other directory same stem with only language-suffixed near miss'
    ManualSubtitle $manual
    TrackMenu 1 1
    $manualInk=CueInk 'manually loaded narrow cue'
    if($manualInk -lt $blank+8){throw 'Manually loaded SRT did not render on the replacement.'}
    OpenFile $missing 'Generated missing sibling'
    StableStart; Start-Sleep -Milliseconds 350; TrackMenu 0 0
    if((CueInk 'missing after manual SRT') -gt $blank+5){throw 'The previous source subtitle persisted.'}
    SameInputs
}
RunCase 'SIDECAR-INPUT' {
    OpenFile $invalid 'Generated directory sibling'
    StableStart; Start-Sleep -Milliseconds 240; TrackMenu 0 0
    $clean=CueInk 'directory in place of SRT'
    Key 0x20
    WaitFor {(Picture) -ge 2} 'An invalid SRT prevented normal playback.'
    OpenFile $oversize 'Generated oversized sibling'
    StableStart; Start-Sleep -Milliseconds 240; TrackMenu 0 0
    if((CueInk 'valid wide cue followed by padding to 4 MiB + 1') -gt $clean+5){throw 'An oversized SRT appeared on the new video.'}
    $locked=[IO.File]::Open($lockedSrt,[IO.FileMode]::Open,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    try {
        OpenFile $unreadable 'Generated unavailable sibling'
        StableStart; Start-Sleep -Milliseconds 240; TrackMenu 0 0
        if((CueInk 'exclusively locked valid SRT') -gt $clean+5){throw 'An inaccessible SRT appeared on the new video.'}
        Key 0x20; WaitFor {(Picture) -ge 2} 'An inaccessible sibling prevented video playback.'
    } finally {$locked.Dispose()}
    SameInputs
}
RunCase 'SIDECAR-RELOAD' {
    # The observer authors a second cue in this disposable fixture to distinguish
    # an actual reload from simply selecting the already parsed external track.
    $movie=Join-Path $secondDir 'refresh me.mp4'
    $srt=[IO.Path]::ChangeExtension($movie,'.srt')
    MakeSidecarMovie $movie 'Generated refreshed sibling' ''
    [IO.File]::WriteAllText($srt,$wide,$utf8)
    $authored=[ordered]@{videoSha256=(Get-FileHash -LiteralPath $movie).Hash;beforeSrtSha256=(Get-FileHash -LiteralPath $srt).Hash}
    $report.observerAuthoredReload=$authored
    OpenFile $movie 'Generated refreshed sibling'
    StableStart; Start-Sleep -Milliseconds 200; TrackMenu 1 1
    $old=CueInk 'wide automatic track before explicit reload'
    TrackMenu 1 1 0
    $blank=CueInk 'None before reopening the matching SRT'
    [IO.File]::WriteAllText($srt,$narrow,$utf8)
    $authored.afterSrtSha256=(Get-FileHash -LiteralPath $srt).Hash
    ManualSubtitle $srt
    TrackMenu 1 1
    $updated=CueInk 'manually reopened and refreshed existing track'
    if($updated -lt $blank+8 -or $old -lt $updated+30){throw "Reload did not display the newly authored narrow cue: wide=$old, blank=$blank, refreshed=$updated."}
    ManualSubtitle $srt; TrackMenu 1 1
    if((Get-FileHash -LiteralPath $srt).Hash -ne $authored.afterSrtSha256 -or (Get-FileHash -LiteralPath $movie).Hash -ne $authored.videoSha256){throw 'The player wrote to a generated refresh input.'}
    SameInputs
}
