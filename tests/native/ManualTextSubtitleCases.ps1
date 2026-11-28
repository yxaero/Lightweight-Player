# Optional TEXT-* cases for the known-frame VFR runner.
if(!$VideoOnlyControl){throw 'Manual text subtitle verification requires its generated video-only control.'}
Add-Type -Path (Join-Path $PSScriptRoot 'TextSubtitlePixels.cs') -ReferencedAssemblies System.Drawing.dll
$textMarker=Join-Path (Split-Path -Parent $exe) 'resume-observer.profile'
if((Split-Path -Leaf $exe) -cne 'resume-ui-observer.exe' -or !(Test-Path -LiteralPath $textMarker -PathType Leaf)){
    throw 'Use the ordinary player test build staged with New-LocalSettingsObserver.ps1 for disposable settings.'
}
$textIdentity=[IO.File]::ReadAllText($textMarker)|ConvertFrom-Json
if($textIdentity.observer -cne $report.playerSha256 -or $textIdentity.provider -cne (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash){throw 'The disposable subtitle test build has an invalid identity.'}
$report.manualTextPlayer=$textIdentity.player
$report.manualTextSettingsResolver=$textIdentity.provider
$textDir=[IO.Directory]::CreateDirectory((Join-Path $run ('local captions '+[char]0x03a9))).FullName
$encoding=[Text.UTF8Encoding]::new($false)
$textInputs=[ordered]@{video=$controlMovie}
$report.textSamples=[Collections.Generic.List[object]]::new()
function TextFile([string]$id,[string]$name,[string]$content){
    $path=Join-Path $textDir $name
    [IO.File]::WriteAllText($path,$content,$encoding)
    $textInputs[$id]=$path
}
$lf=[Environment]::NewLine
$wide=@(('MMMMM '+[char]0x03a9+' MMMMM'),'MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM','MMMMMMMMMMMMMMMM') -join $lf
$thin=@('III','III','III','III','III') -join $lf
$vtt="WEBVTT"+$lf+$lf+'00:00:00.500 --> 00:00:02.000'+$lf+$wide+$lf+$lf+'00:00:04.000 --> 00:00:05.200'+$lf+$thin+$lf
$srt='1'+$lf+'00:00:00,500 --> 00:00:02,000'+$lf+$wide+$lf+$lf+'2'+$lf+'00:00:04,000 --> 00:00:05,200'+$lf+$thin+$lf
$ass=@'
[Script Info]
ScriptType: v4.00+
PlayResX: 384
PlayResY: 216
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Banner,Arial,26,&H000000FF,&H0000FFFF,&H00000000,&H00000000,-1,0,0,0,100,100,0,0,1,0,0,7,18,18,18,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.50,0:00:02.00,Banner,,0,0,0,,ASS RED
'@
$ssa=@'
[Script Info]
ScriptType: v4.00
PlayResX: 384
PlayResY: 216
[V4 Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding
Style: Banner,Arial,26,65280,65535,0,0,-1,0,1,0,0,3,18,18,18,0,1
[Events]
Format: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: Marked=0,0:00:00.50,0:00:02.00,Banner,,0,0,0,,SSA GREEN
'@
TextFile 'vtt' ('explicit '+[char]0x03a9+' captions.vtt') $vtt
TextFile 'ass' 'upper left.ass' $ass
TextFile 'ssa' 'lower right.ssa' $ssa
TextFile 'srt' 'independent cue reference.srt' $srt
TextFile 'bad' 'invalid.vtt' 'generated content without a timed cue'
TextFile 'wrong' 'wrong format.ass' $vtt
TextFile 'empty' 'empty.ssa' ''
TextFile 'over' 'large.vtt' $vtt
TextFile 'limit' 'limit.vtt' $vtt
foreach($entry in @('over','limit')){
    $f=[IO.File]::Open($textInputs[$entry],[IO.FileMode]::Append,[IO.FileAccess]::Write)
    try{
        # A WebVTT NOTE block is legal padding and has no visible cue.
        $note=$encoding.GetBytes($lf+'NOTE '+$lf);$f.Write($note,0,$note.Length)
        $padding=[byte[]]::new(8192);for($i=0;$i -lt $padding.Length;$i++){$padding[$i]=32}
        $remaining=4*1024*1024-$f.Position+([int]($entry -eq 'over'))
        while($remaining -gt 0){$n=[Math]::Min($padding.Length,$remaining);$f.Write($padding,0,$n);$remaining-=$n}
    }finally{$f.Dispose()}
}
function TextMovie([string]$id,[string]$name,[string]$title){
    $path=Join-Path $textDir $name
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$controlMovie,'-map','0:v:0','-c:v','copy','-metadata',('title='+$title),$path))
    $textInputs[$id]=$path
}
foreach($ext in 'vtt','ass','ssa'){
    TextMovie ("only-"+$ext) ("sibling-"+$ext+'.mp4') ("Generated manual-only "+$ext)
    $path=[IO.Path]::ChangeExtension($textInputs["only-"+$ext],'.'+$ext)
    [IO.File]::Copy($textInputs[$ext],$path)
    $textInputs["sibling-"+$ext]=$path
}
$badText='Choose a valid local SRT, VTT, ASS or SSA file up to 4 MiB.'
TextMovie 'notice' 'input notice.mp4' $badText
function TextDigest{
    $result=[ordered]@{};foreach($key in $textInputs.Keys){$path=$textInputs[$key];$info=[IO.FileInfo]::new($path);$result[$key]=[ordered]@{sha256=(Get-FileHash -LiteralPath $path).Hash;bytes=$info.Length;utc=$info.LastWriteTimeUtc.ToString('o')}}
    return $result
}
$report.textInputs=TextDigest
function TextSubmenu([string]$name,[int]$id){
    if([FolderNavigationMenu]::Read($proc.Id,$id)){return}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$name)} ("Missing subtitle submenu "+$name)
    try{WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$id)} 'Waiting for subtitle submenu.' 650}catch{
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,$name)} 'Cannot activate subtitle submenu.'
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$id)} 'Subtitle submenu failed to open.'
    }
}
function TextMenu{
    Focus;[FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Main player menu unavailable.'
    TextSubmenu 'Subtitles' 362
}
function TextCloseMenu{
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Subtitle popup did not dismiss.'
}
function TextCommand([int]$id,[switch]$Style){
    TextMenu
    if($Style){TextSubmenu 'Text style' 369}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$id,$true)} ("Subtitle command "+$id+" unavailable.")
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The selected subtitle command stayed open.'
}
function TextTracks([int]$count,[int]$selected){
    TextMenu
    try{
        if(![FolderNavigationMenu]::ReadLabel($proc.Id,'Track')){
            if($count -ne 0){throw 'Expected manual subtitle track missing.'}
            $report.textSamples.Add([ordered]@{trackCount=0;selected=0});return
        }
        TextSubmenu 'Track' 1000
        $rows=@();$active=-1
        for($i=0;$i -lt 16;$i++){
            $row=[FolderNavigationMenu]::Read($proc.Id,1000+$i);if(!$row){break}
            $rows+=$row.Text;if($row.Checked){$active=$i}
        }
        $report.textSamples.Add([ordered]@{trackCount=$rows.Count-1;selected=$active;labels=$rows})
        if($rows.Count-1 -ne $count -or $active -ne $selected){throw ("Expected "+$count+" subtitles with "+$selected+" selected; observed "+($rows.Count-1)+" / "+$active+".")}
    }finally{TextCloseMenu}
}
function TextLoad([string]$id,[switch]$Menu,[switch]$Cancel,[switch]$Fast){
    if($Menu){TextCommand 362}else{Key 0x54 3}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Manual subtitle picker did not open.'
    $d=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    $filters=@([TextSubtitlePixels]::FilterRows($window,$proc.Id,$d))
    foreach($ext in 'srt','vtt','ass','ssa'){if(($filters -join '|') -notmatch ('(?i)\.'+$ext+'\b')){throw ("The ordinary subtitle picker omits "+$ext+".")}}
    if(!$report.Contains('manualPickerRows')){$report.manualPickerRows=$filters}
    if($Cancel){[PlayerReviewWindows]::DialogButton($window,$proc.Id,$d,2)}
    else{[PlayerReviewWindows]::Submit($window,$proc.Id,$d,$textInputs[$id])}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne $d} 'The file operation did not leave its own picker.'
    Focus;if(!$Fast){Start-Sleep -Milliseconds 300}
}
function TextAt([int]$id){
    if((Picture) -eq $id){ExpectPicture $id;return}
    $time=[double]::Parse($frames[$id].pts_time,$clockFormat)
    $next=[double]::Parse($frames[$id+1].pts_time,$clockFormat)
    [void](SeekBetween (($time+($next-$time)*.26)/[double]::Parse($report.fixture.duration,$clockFormat)))
    Start-Sleep -Milliseconds 250
    $here=Picture
    if($here -ne $id){
        if($here -lt 0 -or [Math]::Abs($here-$id) -gt 2){Key 0x24;ExpectPicture 0;$here=0}
        while($here -ne $id){$direction=[Math]::Sign($id-$here);PressStep $here $direction;$here+=$direction}
    }
    ExpectPicture $id
}
function TextInk([string]$label,[string]$color='white',[double[]]$box=@(.16,.63,.84,.83)){
    [SeekPreviewWindows]::Leave($window,$proc.Id);Start-Sleep -Milliseconds 140
    $ink=[TextSubtitlePixels]::Scan($window,$proc.Id,$box[0],$box[1],$box[2],$box[3],$color)
    $frame=Picture
    $report.textSamples.Add([ordered]@{action=$label;frame=$frame;pts=$frames[$frame].pts_time;color=$color;region=$box;glyphs=$ink})
    return $ink
}
function TextCheck([bool]$condition,[string]$message){if(!$condition){throw $message}}
RunCase 'TEXT-PICK' {
    TextAt 3;$pos=[PlayerReviewWindows]::Position($window,$proc.Id)
    foreach($item in @(@{id='vtt';n=1},@{id='ass';n=2},@{id='ssa';n=3})){
        TextLoad $item.id -Menu:($item.id -eq 'ass');ExpectPicture 3
        TextCheck (([PlayerReviewWindows]::Position($window,$proc.Id) -eq $pos) -and ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play')) 'Subtitle load changed the paused picture or playhead.'
        TextTracks $item.n $item.n
    }
    TextLoad '' -Cancel;TextTracks 3 3;ExpectPicture 3
    Key 0x20;WaitFor {(Picture) -gt 3} 'Video did not advance after manual subtitle picking.'
}
RunCase 'TEXT-VTT' {
    TextAt 3;$blank=TextInk 'bare frame before WebVTT'
    TextLoad 'srt';TextTracks 1 1;$refWide=TextInk 'independent SRT wide Unicode multiline reference'
    TextAt 10;$refThin=TextInk 'independent SRT narrow multiline reference'
    TextLoad 'vtt';TextTracks 2 2
    $thin=TextInk 'second WebVTT cue'
    TextAt 7;$clear=TextInk 'cue-free interval'
    TextAt 3;$wideInk=TextInk 'first WebVTT cue, Unicode and line break'
    TextCheck ($refWide.Count -gt $refThin.Count+20 -and $refThin.Count -gt $blank.Count+3) 'The independently authored reference cues were not distinguishable.'
    TextCheck ([Math]::Abs($wideInk.Count-$refWide.Count) -le [Math]::Max(6,.17*$refWide.Count) -and [Math]::Abs($thin.Count-$refThin.Count) -le [Math]::Max(4,.2*$refThin.Count) -and $clear.Count -le $blank.Count+3) 'WebVTT pictures did not match the SRT reference or quiet interval.'
    Key 0x43;$hidden=TextInk 'WebVTT hidden'
    Key 0x43;$again=TextInk 'WebVTT shown'
    TextCheck ($hidden.Count -le $blank.Count+3 -and $again.Count -ge $refWide.Count*.82) 'Visibility failed to remove or restore the WebVTT cue.'
    TextAt 1;$early=TextInk 'before authored 500 ms onset'
    Key 0xdb 1;Start-Sleep -Milliseconds 80;Key 0xdb 1
    $shift=TextInk 'same picture after 200 ms earlier'
    Key 0xdc 1;$reset=TextInk 'timing reset at same picture'
    TextCheck ($early.Count -le $blank.Count+3 -and $shift.Count -gt $early.Count+20 -and $reset.Count -le $blank.Count+3) 'Subtitle delay did not move the cue across the independently known frame.'
}
RunCase 'TEXT-STYLES' {
    TextAt 3;$redBox=@(.03,.08,.52,.39);$greenBox=@(.55,.69,.97,.94)
    foreach($item in @(@{id='ass';n=1;color='red';box=$redBox;quiet=$greenBox},@{id='ssa';n=2;color='green';box=$greenBox;quiet=$redBox})){
        TextAt 3;TextLoad $item.id;TextTracks $item.n $item.n
        $original=TextInk ($item.id+' as authored') $item.color $item.box
        $quiet=TextInk ($item.id+' opposite corner') $item.color $item.quiet
        TextCheck ($original.Count -gt 35 -and $quiet.Count -lt 4) ('Authored '+$item.id+' color and placement did not match.')
        Key 0x43;$hidden=TextInk ($item.id+' hidden') $item.color $item.box
        Key 0x43;$shown=TextInk ($item.id+' visible') $item.color $item.box
        TextCheck ($hidden.Count -lt 4 -and $shown.Count -ge .88*$original.Count) 'Hiding or restoring a styled cue did not preserve its location.'
        if($item.id -eq 'ass'){
            for($i=0;$i -lt 3;$i++){TextCommand 367 -Style;Start-Sleep -Milliseconds 150}
            $override=TextInk 'ASS after size increase' $item.color $item.box
            TextCommand 369 -Style;$restored=TextInk 'ASS after restoring default' $item.color $item.box
            TextCheck ($override.Count -gt 1.18*$original.Count -and [Math]::Abs($restored.Count-$original.Count) -le [Math]::Max(8,.12*$original.Count)) 'The size override or authored-size restoration was not visible.'
        }
        TextAt 7;$later=TextInk ($item.id+' outside its dialogue') $item.color $item.box
        TextCheck ($later.Count -lt 4) 'Authored dialogue remained after its end.'
    }
}
RunCase 'TEXT-SOURCE' {
    TextAt 3;TextLoad 'ass' -Fast
    foreach($ext in 'vtt','ass','ssa'){
        OpenFile $textInputs["only-"+$ext] ('Generated manual-only '+$ext);StableStart;TextAt 3;TextTracks 0 0
        $blank=TextInk ('same-stem '+$ext+' remains manual')
        TextCheck ($blank.Count -le 5) 'Unexpected subtitle glyphs on a replacement.'
    }
    TextLoad 'ssa' -Fast;Key 0x57 3
    WaitFor {$proc.Refresh();!$proc.MainWindowTitle.Contains('Generated manual-only')} 'The source did not close after manual SSA.'
    OpenFile $controlMovie 'Generated frame identity control';StableStart;TextTracks 0 0
}
RunCase 'TEXT-INPUT' {
    OpenFile $textInputs.notice $badText;StableStart
    $reference=[FolderNavigationMenu]::CaptionMask($window,$proc.Id)
    OpenFile $controlMovie 'Generated frame identity control';StableStart;TextAt 3
    TextLoad 'vtt';TextTracks 1 1;$original=TextInk 'accepted VTT before rejection'
    foreach($bad in 'empty','bad','wrong','over'){
        TextLoad $bad -Fast
        WaitFor {([FolderNavigationMenu]::CaptionMask($window,$proc.Id)) -ceq $reference} ('Expected ordinary input-rejection feedback for '+$bad) 2100
        TextTracks 1 1;ExpectPicture 3;$held=TextInk ('valid VTT after '+$bad)
        TextCheck ($held.Count -ge .85*$original.Count) 'A rejected file changed the rendered prior cue.'
    }
    TextLoad 'limit';TextTracks 2 2;$restored=TextInk 'valid exactly 4 MiB VTT selected after failures'
    TextCheck ($restored.Count -ge .85*$original.Count) 'The valid size-boundary file did not render.'
}
$again=TextDigest
$report.textInputsUnchanged=$true
foreach($key in $textInputs.Keys){
    if($again[$key].sha256 -cne $report.textInputs[$key].sha256 -or $again[$key].utc -cne $report.textInputs[$key].utc){$report.textInputsUnchanged=$false;throw 'A generated manual subtitle source changed.'}
}
