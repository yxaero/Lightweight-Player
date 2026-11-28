# Generated POS-* cases for the ordinary player and its disposable settings resolver.
if(!$VideoOnlyControl){throw 'Subtitle position observations require the generated video-only control.'}
$posMarker=Join-Path (Split-Path -Parent $exe) 'resume-observer.profile'
if((Split-Path -Leaf $exe) -cne 'resume-ui-observer.exe' -or !(Test-Path -LiteralPath $posMarker -PathType Leaf)){throw 'Stage the ordinary player with New-LocalSettingsObserver.ps1 first.'}
$posIdentity=[IO.File]::ReadAllText($posMarker)|ConvertFrom-Json
if($posIdentity.observer -cne $report.playerSha256 -or $posIdentity.provider -cne (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash){throw 'The disposable settings resolver or player identity changed.'}
foreach($class in 'TextSubtitlePixels','AspectReviewWindows','CaptionGuidanceWindows','InspectorWindows'){
    if(!($class -as [type])){Add-Type -Path (Join-Path $PSScriptRoot ($class+'.cs')) -ReferencedAssemblies System.Drawing.dll}
}
$report.positionPlayer=$posIdentity.player
$report.positionSettingsResolver=$posIdentity.provider
$report.positionObservations=[Collections.Generic.List[object]]::new()
$report.positionLimits=@('Rejected engine property writes and reordered IPC replies require separate engine controls.','Only the selected primary generated SRT and ASS tracks and this local viewport are observed.')
$posDir=[IO.Directory]::CreateDirectory((Join-Path $run 'subtitle-position')).FullName
$posPaths=[ordered]@{movie=(Join-Path $posDir 'reference.mp4');srt=(Join-Path $posDir 'dialogue.srt');ass=(Join-Path $posDir 'placements.ass')}
# Retain the known frame color under the harness sampling point and add two static red registration marks.
$field='drawbox=x=0:y=0:w=iw:h=12:color=0x202020:t=fill,drawbox=x=0:y=86:w=iw:h=ih-86:color=0x202020:t=fill,drawbox=x=0:y=0:w=36:h=ih:color=0x202020:t=fill,drawbox=x=146:y=0:w=iw-146:h=ih:color=0x202020:t=fill,drawbox=x=20:y=104:w=8:h=8:color=red:t=fill,drawbox=x=356:y=104:w=8:h=8:color=red:t=fill'
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$controlMovie,'-map','0:v:0','-vf',$field,'-fps_mode:v','passthrough','-enc_time_base:v','demux','-c:v','libx264','-threads','2','-pix_fmt','yuv420p','-metadata','title=Generated subtitle position reference',$posPaths.movie))
$posTimeline=(Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_frames','-show_entries','frame=pts_time','-of','json',$posPaths.movie)|ConvertFrom-Json).frames
if(($posTimeline.pts_time -join ',') -cne ($frames.pts_time -join ',')){throw 'Generated reference video has different presentation times.'}
$posEncoding=[Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllLines($posPaths.srt,@('1','00:00:00,250 --> 00:00:08,000','POSITION REFERENCE','I','I','I','I',''),$posEncoding)
$posAss=@'
[Script Info]
ScriptType: v4.00+
PlayResX: 384
PlayResY: 216
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Dialogue,Arial,19,&H000000FF,&H000000FF,&H00000000,&H00000000,-1,0,0,0,100,100,0,0,1,1,0,2,12,12,50,1
Style: Sign,Arial,19,&H0000FF00,&H0000FF00,&H00000000,&H00000000,-1,0,0,0,100,100,0,0,1,1,0,7,12,12,12,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.25,0:00:02.00,Dialogue,,0,0,0,,ORDINARY DIALOGUE
Dialogue: 0,0:00:02.50,0:00:05.00,Sign,,0,0,0,,{\an7\pos(72,68)}ANCHORED SIGN
'@
[IO.File]::WriteAllText($posPaths.ass,$posAss,$posEncoding)
function PosDigest{
    $out=[ordered]@{}
    foreach($name in $posPaths.Keys){
        $p=$posPaths[$name]
        $out[$name]=[ordered]@{sha256=(Get-FileHash -LiteralPath $p).Hash;lastWriteUtc=(Get-Item -LiteralPath $p).LastWriteTimeUtc.Ticks}
    }
    return $out
}
$report.positionInputs=PosDigest
function PosAssert([bool]$ok,[string]$reason){if(!$ok){throw $reason}}
function PosGroup([string]$name,[int]$child){
    if([FolderNavigationMenu]::Read($proc.Id,$child)){return}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$name)} ('Missing native submenu '+$name)
    try{WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$child)} ('Waiting for '+$name) 650}
    catch{
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,$name)} ('Could not open '+$name)
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$child)} ('Native submenu did not open: '+$name)
    }
}
function PosSubtitles{
    Focus
    [CaptionGuidanceWindows]::Click($window,$proc.Id,$true)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Player menu did not open.'
    PosGroup 'Subtitles' 362
}
function PosDismiss{
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Player menu stayed open.'
}
$posNames=@{430='Raise subtitles';431='Lower subtitles';432='Reset position'}
function PosMenuValue([int]$expect){
    $row=[FolderNavigationMenu]::ReadLabel($proc.Id,'Position   ')
    $states=@()
    foreach($command in 430,431,432){
        $action=[FolderNavigationMenu]::Read($proc.Id,$command)
        PosAssert ($action -and $action.Text.StartsWith($posNames[$command])) ('Missing placement action '+$command)
        $states+=$action.Enabled
    }
    $report.positionObservations.Add([ordered]@{action='read position menu';expected=$expect;observed=if($row){$row.Text}else{$null};enabled=$states})
    if($expect -lt 0){
        PosAssert (!$row -and ($states -notcontains $true)) 'The unavailable track exposed an active or stale position.'
    }else{
        $note=[FolderNavigationMenu]::ReadLabel($proc.Id,'Authored signs may keep their position')
        PosAssert ($note -and !$note.Enabled) 'The active Position menu omitted the authored-sign limitation.'
        PosAssert ($row -and !$row.Enabled -and $row.Text -match '^\s*Position\s+(\d+)%$' -and [int]$Matches[1] -eq $expect) ('Wrong or missing engine-observed position, expected '+$expect+'%.')
        PosAssert ($states[0] -eq ($expect -gt 0) -and $states[1] -eq ($expect -lt 100)) 'Raise or Lower had an incorrect boundary state.'
    }
}
function PosRead([int]$expect){
    PosSubtitles
    try{PosGroup 'Position' 430;PosMenuValue $expect}finally{PosDismiss}
}
function PosPick([int]$command,[string]$group='Position'){
    PosSubtitles
    PosGroup $group $command
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$command,$true)} ('Could not select enabled native command '+$command)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Placement or style action stayed open.'
}
function PosHighlight([string]$name){
    for($i=0;$i -lt 55;$i++){
        if([CaptionGuidanceWindows]::Highlight($window,$proc.Id,$name) -eq 2){return}
        Key 0x28;Start-Sleep -Milliseconds 30
    }
    throw ('Arrow navigation could not reach '+$name)
}
function PosKeyboard([int]$command){
    # A pointer click may leave focus on the menu button. Re-enter it through genuine keyboard navigation.
    if([CaptionGuidanceWindows]::Focused($window,$proc.Id) -eq 'menu'){Key 9 2;Start-Sleep -Milliseconds 45}
    for($i=0;$i -lt 20 -and [CaptionGuidanceWindows]::Focused($window,$proc.Id) -ne 'menu';$i++){Key 9;Start-Sleep -Milliseconds 45}
    PosAssert ([CaptionGuidanceWindows]::Focused($window,$proc.Id) -eq 'menu') 'Tab did not reach the Player menu.'
    Key 0x0d
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Enter did not open the native menu.'
    PosHighlight 'Subtitles';Key 0x27
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,362)} 'Right Arrow did not open Subtitles.'
    PosHighlight 'Position';Key 0x27
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,430)} 'Right Arrow did not open Position.'
    PosHighlight $posNames[$command];Key 0x0d
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Enter did not activate the placement command.'
}
function PosLoad([string]$name){
    Key 0x54 3
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Subtitle picker did not open.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$posPaths[$name])
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne $dlg} 'Subtitle picker did not close.'
    Focus;Start-Sleep -Milliseconds 330
}
function PosState([int]$selected){
    PosSubtitles
    try{
        PosAssert ([FolderNavigationMenu]::Read($proc.Id,360).Checked) 'Selected subtitle was hidden.'
        PosGroup 'Track' 1000
        $track=[FolderNavigationMenu]::Read($proc.Id,(1000+$selected))
        PosAssert ($track -and $track.Checked) 'The selected text track changed.'
    }finally{PosDismiss}
    PosSubtitles
    try{PosGroup 'Timing' 363;$delay=[FolderNavigationMenu]::ReadLabel($proc.Id,'Delay   ')
        PosAssert ($delay -and $delay.Text -match '^Delay\s+-?\d+ ms$') 'Cannot read subtitle delay.'
    }finally{PosDismiss}
    PosSubtitles
    try{PosGroup 'Text style' 366;$style=[FolderNavigationMenu]::ReadLabel($proc.Id,'sans-serif   ')
        PosAssert ($style -and $style.Text -match '\s+\d+%$') 'Cannot read the disposable default font and current size.'
    }finally{PosDismiss}
    $state=[ordered]@{track=$track.Text;visible=$true;delay=$delay.Text;style=$style.Text}
    $report.positionObservations.Add($state)
    return ($state|ConvertTo-Json -Compress)
}
function PosAt([int]$want){
    $current=Picture
    if($current -lt 0 -or $current -gt 23){StableStart;$current=0}
    while($current -ne $want){$dir=[Math]::Sign($want-$current);PressStep $current $dir;$current+=$dir}
    ExpectPicture $want
}
function PosStart{
    OpenFile $posPaths.movie 'Generated subtitle position reference'
    StableStart
    PosAt 2
}
function PosInk([string]$name,[int]$frame,[string]$kind){
    ExpectPicture $frame
    PosAssert ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ceq 'Play') 'The paused player resumed.'
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    Start-Sleep -Milliseconds 140
    $client=[AspectReviewWindows]::Read($window,$proc.Id).Client
    $view=@([InspectorWindows]::VideoBounds($window,$proc.Id).Split(',')|ForEach-Object {[int]$_})
    PosAssert (($view[3]-$view[1]) -ge 360) 'Visible video viewport is less than 360 physical pixels high.'
    # Limit the white sample to the left portion of the wide first line. The four centered I lines keep it above the transport.
    $box=switch($kind){'srt'{.13,.14,.485,.83};'ass'{.17,.22,.83,.83};'sign'{.08,.18,.79,.64}}
    $color=switch($kind){'srt'{'white'};'ass'{'red'};'sign'{'green'}}
    $ink=[TextSubtitlePixels]::Scan($window,$proc.Id,$box[0],$box[1],$box[2],$box[3],$color)
    $leftMark=[TextSubtitlePixels]::Scan($window,$proc.Id,.015,.34,.16,.66,'red')
    $rightMark=[TextSubtitlePixels]::Scan($window,$proc.Id,.84,.34,.985,.66,'red')
    PosAssert ($leftMark.Count -ge 3 -and $rightMark.Count -ge 3) 'Fixed video registration marks were missing.'
    $item=[ordered]@{action=$name;frame=$frame;pts=$frames[$frame].pts_time;rail=[PlayerReviewWindows]::Position($window,$proc.Id);kind=$kind;width=$client.Width;height=$client.Height;viewport=$view;marks=($leftMark.Mask+','+$rightMark.Mask);box=$box;ink=$ink;topPx=[Math]::Round($client.Height*$ink.Top);leftPx=[Math]::Round($client.Width*$ink.Left);rightPx=[Math]::Round($client.Width*$ink.Right)}
    $report.positionObservations.Add($item)
    return $item
}
function PosCompare($base,$view,[string]$mode){
    PosAssert ($base.frame -eq $view.frame -and $base.rail -eq $view.rail -and $base.marks -ceq $view.marks -and ($base.viewport -join ',') -ceq ($view.viewport -join ',') -and $base.width -eq $view.width -and $base.height -eq $view.height) 'Frame, playhead, viewport or registration marks changed.'
    PosAssert ($base.ink.Count -ge 14 -and $view.ink.Count -ge 14) 'No measurable subtitle glyphs.'
    $delta=$view.topPx-$base.topPx
    $report.positionObservations.Add([ordered]@{from=$base.action;to=$view.action;deltaYpx=$delta;oracle=$mode})
    PosAssert ([Math]::Abs($base.leftPx-$view.leftPx) -le 6 -and [Math]::Abs($base.rightPx-$view.rightPx) -le 6) 'The measured text moved horizontally or changed width.'
    switch($mode){
        'raise'{PosAssert ($delta -le -4) 'The rendered cue did not rise at least four pixels.'}
        'lower'{PosAssert ($delta -ge 4) 'The rendered cue did not lower at least four pixels.'}
        'restore'{PosAssert ([Math]::Abs($delta) -le 2 -and $base.ink.Mask -ceq $view.ink.Mask) 'The restored or explicitly anchored glyph mask changed.'}
    }
}
function PosSequence([string]$kind,[int]$track){
    PosAt 2
    PosRead 100
    $initialState=PosState $track
    $start=PosInk ($kind+' baseline') 2 $kind
    PosAssert ($start.ink.Count -ge 14 -and $start.ink.Top -gt .35 -and $start.ink.Top -lt .81) 'The ordinary cue is outside its authored baseline region.'
    if($kind -eq 'ass'){
        PosAt 7;$sign=PosInk 'authored sign baseline' 7 sign
        PosAssert ($sign.ink.Count -ge 14 -and $sign.ink.Left -gt .10 -and $sign.ink.Left -lt .32 -and $sign.ink.Top -gt .23 -and $sign.ink.Top -lt .53) 'Explicit green sign is outside its authored region.'
        PosAt 2
    }
    $prior=$start
    foreach($cmd in @(@(430,95,'raise'),@(431,100,'lower'),@(430,95,'raise'),@(432,100,'restore'))){
        PosPick $cmd[0];PosRead $cmd[1]
        $ink=PosInk ($kind+' '+$cmd[2]+' '+$cmd[1]) 2 $kind
        if($cmd[2] -eq 'restore'){PosCompare $start $ink 'restore'}else{PosCompare $prior $ink $cmd[2]}
        if($kind -eq 'ass'){
            PosAt 7;$now=PosInk ('authored sign '+$cmd[2]+' '+$cmd[1]) 7 sign
            PosCompare $sign $now 'restore';PosAt 2
        }
        $prior=$ink
    }
    PosAssert ((PosState $track) -ceq $initialState) 'Track, visibility, delay, font or size changed during placement commands.'
}
RunCase 'POS-MENU' {
    PosRead -1
    PosStart;PosRead -1;PosLoad srt;PosRead 100
    foreach($move in @(@(430,95),@(431,100),@(430,95),@(432,100))){PosKeyboard $move[0];PosRead $move[1]}
    PosPick 430;PosRead 95
    OpenFile $controlMovie 'Generated frame identity control';StableStart;PosRead -1
    Key 0x57 3
    WaitFor {$proc.Refresh();!$proc.MainWindowTitle.Contains('Generated frame identity control')} 'The loaded source did not close.'
    PosRead -1
}
RunCase 'POS-SRT' {
    PosStart
    $blank=PosInk 'bare frame before SRT' 2 srt
    PosAssert ($blank.ink.Count -eq 0) 'The white glyph channel is nonempty without subtitles.'
    PosLoad srt;PosSequence srt 1
}
RunCase 'POS-ASS' {
    PosStart
    $blank=PosInk 'bare frame before ASS dialogue' 2 ass
    PosAt 7;$blankSign=PosInk 'bare frame before ASS sign' 7 sign
    PosAssert ($blank.ink.Count -eq 0 -and $blankSign.ink.Count -eq 0) 'The colored glyph channels are nonempty before ASS selection.'
    PosAt 2;PosLoad ass;PosSequence ass 1
    PosLoad srt;PosSequence srt 2
}
RunCase 'POS-BOUNDS' {
    PosStart;PosLoad srt;PosRead 100
    $default=PosState 1
    PosPick 367 'Text style';$custom=PosState 1
    PosAssert ($custom -cne $default) 'Larger text did not establish a custom size.'
    $styled=PosInk 'custom style before placement' 2 srt
    for($value=95;$value -ge 0;$value-=5){PosPick 430;PosRead $value}
    PosPick 431;PosRead 5
    PosPick 432;PosRead 100
    PosAssert ((PosState 1) -ceq $custom) 'Position reset lost custom text styling.'
    $restored=PosInk 'custom style after reset' 2 srt
    PosCompare $styled $restored 'restore'
    PosPick 430;PosRead 95
    OpenFile $controlMovie 'Generated frame identity control';StableStart;PosRead -1
    PosLoad srt;PosRead 100
}
$posAfter=PosDigest
$report.positionInputsUnchanged=($report.positionInputs|ConvertTo-Json -Compress) -ceq ($posAfter|ConvertTo-Json -Compress)
if(!$report.positionInputsUnchanged){throw 'A generated subtitle position input changed.'}
