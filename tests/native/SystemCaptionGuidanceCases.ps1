# Optional CAPTION-* probes use the shipping UI with a private settings resolver.
$captionMarker=Join-Path (Split-Path -Parent $exe) 'resume-observer.profile'
if((Split-Path -Leaf $exe) -cne 'resume-ui-observer.exe' -or !(Test-Path -LiteralPath $captionMarker -PathType Leaf)){throw 'A staged player with a disposable settings resolver is required.'}
$captionIdentity=[IO.File]::ReadAllText($captionMarker)|ConvertFrom-Json
if($captionIdentity.observer -cne $report.playerSha256 -or $captionIdentity.provider -cne (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash){throw 'The disposable player identity has changed.'}
$report.captionsShippingPlayer=$captionIdentity.player
$report.captionsSettingsResolver=$captionIdentity.provider
if(!('InspectorWindows' -as [type])){Add-Type -Path (Join-Path $PSScriptRoot 'InspectorWindows.cs')}
Add-Type -Path (Join-Path $PSScriptRoot 'CaptionGuidanceWindows.cs') -ReferencedAssemblies System.Drawing.dll
$report.captionObservations=[Collections.Generic.List[object]]::new()
$guideDir=[IO.Directory]::CreateDirectory((Join-Path $run 'system caption samples')).FullName
$fixtureVideo=Join-Path $guideDir 'guide.mp4'
$noticeFiles=[ordered]@{}
$notices=[ordered]@{C='AI captions: Not available';T='AI translation: Not available';B='Bilingual captions: Not available'}
$captionFiles=[ordered]@{}
function CaptionMovie([string]$name,[string]$path,[string]$title){
    $source=if($VideoOnlyControl){$controlMovie}else{$clip}
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$source,'-map','0','-c','copy','-metadata',('title='+$title),$path))
    $captionFiles[$name]=$path
}
CaptionMovie 'movie' $fixtureVideo 'Generated system guidance frame identity'
$captionFiles.subtitle=[IO.Path]::ChangeExtension($fixtureVideo,'.srt')
$lines=@('1','00:00:00,000 --> 00:00:10,000','MMMMMMMMMMMM','MMMMMMMMMMMM','MMMMMMMMMMMM','MMMMMMMMMMMM','MMMMMMMMMMMM','')
[IO.File]::WriteAllLines($captionFiles.subtitle,$lines,[Text.UTF8Encoding]::new($false))
foreach($letter in $notices.Keys){
    $noticeFiles[$letter]=Join-Path $guideDir ('reference-'+$letter+'.mp4')
    CaptionMovie ('reference-'+$letter) $noticeFiles[$letter] $notices[$letter]
}
function CaptionDigest{
    $out=[ordered]@{};foreach($entry in $captionFiles.Keys){
        $p=$captionFiles[$entry];$out[$entry]=[ordered]@{sha256=(Get-FileHash -LiteralPath $p).Hash;utc=([IO.FileInfo]::new($p)).LastWriteTimeUtc.ToString('o')}
    };return $out
}
$report.captionInputs=CaptionDigest
function CapAssert([bool]$ok,[string]$reason){if(!$ok){throw $reason}}
function CapOwnedText {return [InspectorWindows]::Text($window,$proc.Id)}
function CapFrame {return [RangeReviewWindows]::Identify([CaptionGuidanceWindows]::PictureRGB($window,$proc.Id),$palette)}
function CapFocused {return [CaptionGuidanceWindows]::Focused($window,$proc.Id)}
function CapWaitHidden {WaitFor {(CapOwnedText) -ceq ''} 'The in-canvas guide did not dismiss.'}
function CapGroup([string]$name,[int]$id){
    if($null -ne [FolderNavigationMenu]::Read($proc.Id,$id)){return}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$name)} ('Missing submenu '+$name)
    try{WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$id)} 'Waiting for hover.' 650}
    catch{
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,$name)} ('Could not select '+$name)
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$id)} ('Missing row under '+$name)
    }
}
function CapControls{
    Focus
    [CaptionGuidanceWindows]::Click($window,$proc.Id,$true)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Clicking the Player menu did not show file commands.'
}
function CapTracks{
    CapControls
    try{
        CapGroup 'Subtitles' 362
        $visible=[FolderNavigationMenu]::Read($proc.Id,360)
        CapGroup 'Track' 1000
        $none=[FolderNavigationMenu]::Read($proc.Id,1000);$first=[FolderNavigationMenu]::Read($proc.Id,1001)
        CapAssert ($visible.Checked -and $first.Checked -and !$none.Checked) 'The selected generated subtitle or its visibility changed.'
        $report.captionObservations.Add([ordered]@{selectedTrack=1;label=$first.Text;visible=$visible.Checked})
    }finally{
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The native menu did not dismiss.'
    }
}
function CapKeyboardRow([string]$name){
    for($i=0;$i -lt 55;$i++){
        if([CaptionGuidanceWindows]::Highlight($window,$proc.Id,$name) -eq 2){return}
        Key 0x28;Start-Sleep -Milliseconds 28
    }
    throw ('Arrow navigation could not highlight '+$name+'.')
}
function CapOpen([bool]$keyboard){
    if($keyboard){
        for($i=0;$i -lt 20 -and (CapFocused) -ne 'menu';$i++){Key 9;Start-Sleep -Milliseconds 45}
        CapAssert ((CapFocused) -eq 'menu') 'Tab did not reach the visible Player menu.'
        Key 0x0d
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'The focused menu button did not open with Enter.'
        CapKeyboardRow 'Subtitles';Key 0x27
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,426)} 'The subtitle submenu lacks the caption guidance command.'
        CapKeyboardRow 'Windows Live Captions';Key 0x0d
    }else{
        CapControls;CapGroup 'Subtitles' 362
        $entry=[FolderNavigationMenu]::Read($proc.Id,426)
        CapAssert ($entry -and $entry.Enabled -and $entry.Text -match '^Windows Live Captions') 'The native subtitle menu has no enabled Windows Live Captions entry.'
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,426,$true)} 'Pointer could not choose the guidance row.'
    }
    WaitFor {[CaptionGuidanceWindows]::Bounded($window,$proc.Id)} 'The read-only guide and its Close button did not appear within the player.'
    $body=CapOwnedText
    foreach($required in @('Windows Live Captions','Windows\s*\+\s*Ctrl\s*\+\s*L','Settings\W+Accessibility\W+Captions','Windows 11.{0,25}22H2 or later','Windows.{0,35}own window','other audio','microphone','first use','speech files','your language','skip setup','keep watching','switch is missing')){
        CapAssert ($body -match $required) ('The displayed guidance omitted '+$required+'.')
    }
    if($body -match 'translat'){foreach($required in 'supported languages','compatible Copilot\+ PCs','24H2 or later'){CapAssert ($body -match $required) ('The translation statement omitted '+$required)}}
    CapAssert ($body -notmatch 'NPU.*(active|in use)|transcription (is active|running)|language pack (is installed|ready)') 'The guidance asserted an unobserved system state.'
    CapAssert ((CapFocused) -eq 'guide') 'The visible read-only instructions did not receive keyboard focus.'
    $report.captionObservations.Add([ordered]@{entry=if($keyboard){'keyboard Tab, Enter, arrows, Enter'}else{'pointer Player menu and subtitle row'};text=$body;readOnly=$true;bounded=$true;focused='guide'})
}
function CapSource{
    OpenFile $fixtureVideo 'Generated system guidance frame identity';StableStart
    Start-Sleep -Milliseconds 250;CapTracks
}
function CapMotion([string]$stage,[int]$count){
    $seen=[Collections.Generic.List[int]]::new();$trace=[Collections.Generic.List[object]]::new()
    $clock=[Diagnostics.Stopwatch]::StartNew();$last=''
    do{
        $rgb=[CaptionGuidanceWindows]::PictureRGB($window,$proc.Id);$sample=[RangeReviewWindows]::Identify($rgb,$palette)
        $rail=[PlayerReviewWindows]::Position($window,$proc.Id)
        if($sample -ge 0 -and !$seen.Contains($sample)){$seen.Add($sample)}
        $point=$rgb+' '+$rail
        if($point -cne $last){$trace.Add([ordered]@{ms=$clock.ElapsedMilliseconds;rgb=$rgb;frame=$sample;rail=$rail});$last=$point}
        Start-Sleep -Milliseconds 55
    }while($seen.Count -lt $count -and $clock.ElapsedMilliseconds -lt 3100)
    $report.captionObservations.Add([ordered]@{motion=$stage;frames=$seen;trace=$trace;transport=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)})
    CapAssert ($seen.Count -ge $count -and $seen[0] -lt $seen[1]) ('Generated video did not progress during '+$stage+'.')
}
RunCase 'CAPTION-POINTER' {
    CapSource
    $geometry=[InspectorWindows]::VideoBounds($window,$proc.Id)
    Key 0x1b;Key 0x20;CapMotion 'before guidance' 3
    CapOpen $false
    CapMotion 'guidance visible' 3
    CapAssert ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause') 'Entry paused ordinary playback.'
    [CaptionGuidanceWindows]::Click($window,$proc.Id,$false);CapWaitHidden
    Key 0x20;WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'} 'Space did not pause playback after pointer dismissal.'
    $proc.Refresh();CapAssert ($proc.MainWindowTitle.Contains('Generated system guidance frame identity') -and [InspectorWindows]::VideoBounds($window,$proc.Id) -eq $geometry) 'The source or viewport changed during guidance.'
    CapTracks;$report.captionObservations.Add([ordered]@{geometry=$geometry;pointerDismissed=$true;spacePaused=$true})
}
RunCase 'CAPTION-KEYBOARD' {
    CapSource
    Key 0x1b;Key 0xbe;ExpectPicture 1
    $position=[PlayerReviewWindows]::Position($window,$proc.Id);$geometry=[InspectorWindows]::VideoBounds($window,$proc.Id)
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    $ink=[FolderNavigationMenu]::SubtitleInk($window,$proc.Id)
    CapOpen $true
    $before=[CaptionGuidanceWindows]::FocusPixels($window,$proc.Id)
    Key 9;WaitFor {(CapFocused) -eq 'close'} 'Tab did not reach Close guidance.'
    Start-Sleep -Milliseconds 250
    $after=[CaptionGuidanceWindows]::FocusPixels($window,$proc.Id)
    CapAssert ($after -ne $before) 'Focused Close guidance had no observable change in its pixels.'
    foreach($ignored in 1..3){CapAssert ((CapFrame) -eq 1) 'The paused picture moved under the keyboard guide.';Start-Sleep -Milliseconds 100}
    Key 0x0d;CapWaitHidden
    $focusHistory=[Collections.Generic.List[string]]::new()
    $report.captionObservations.Add([ordered]@{dismissalFocus=$focusHistory})
    WaitFor {$focus=CapFocused;if(!$focusHistory.Contains($focus)){$focusHistory.Add($focus)};$focus -eq 'surface'} 'The guide did not return input to the player.' 1500
    $returned=CapFocused
    CapAssert ([PlayerReviewWindows]::Position($window,$proc.Id) -eq $position -and [InspectorWindows]::VideoBounds($window,$proc.Id) -eq $geometry) 'The paused position or geometry changed.'
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    $afterInk=[FolderNavigationMenu]::SubtitleInk($window,$proc.Id)
    CapAssert ($ink -gt 10 -and $ink -eq $afterInk) 'Rendered subtitle glyphs changed across the guidance.'
    Key 0x20;CapMotion 'Space immediately after guidance dismissal' 3
    Key 0x1b
    CapTracks
    $report.captionObservations.Add([ordered]@{pausedFrame=1;pausedPts=$frames[1].pts_time;rail=$position;geometry=$geometry;focusBefore=$before;focusAfter=$after;returned=$returned;subtitleSamples=@($ink,$afterInk);spaceResumed=$true})
}
RunCase 'CAPTION-RESERVED' {
    $masks=@{}
    foreach($letter in $notices.Keys){
        OpenFile $noticeFiles[$letter] $notices[$letter];StableStart
        $masks[$letter]=[FolderNavigationMenu]::CaptionMask($window,$proc.Id)
    }
    CapSource
    foreach($state in 'loaded','empty'){
        if($state -eq 'empty'){
            Key 0x57 3
            WaitFor {$proc.Refresh();!$proc.MainWindowTitle.Contains('Generated system guidance frame identity')} 'The generated source did not close.'
        }else{Key 0x20;WaitFor {(CapFrame) -ge 1} 'Generated playback failed to start.'}
        foreach($letter in $notices.Keys){
            [CaptionGuidanceWindows]::Reserved($window,$proc.Id,$letter)
            if($state -eq 'loaded'){
                WaitFor {[FolderNavigationMenu]::CaptionMask($window,$proc.Id) -ceq $masks[$letter]} ('The loaded Alt+'+$letter+' notice did not match its generated reference.') 1900
            }else{
                Start-Sleep -Milliseconds 180
                $imagePath=Join-Path $run ('empty-reserved-'+$letter+'.png')
                $words=[CaptionGuidanceWindows]::EmptyWords($window,$proc.Id,$notices[$letter],$imagePath)
                $report.captionObservations.Add([ordered]@{emptyNotice=$notices[$letter];nativeWordShape=$words;generatedCropSha256=(Get-FileHash -LiteralPath $imagePath).Hash})
                CapAssert ($words.OnePixelFScore -ge .94 -and $words.Similarity -ge .46) ('The empty-source canvas did not match '+$notices[$letter]+'.')
                # The independently rendered names have different glyph patterns and widths.
                $other=if($letter -eq 'C'){'T'}else{'C'}
                $contrast=[CaptionGuidanceWindows]::EmptyWords($window,$proc.Id,$notices[$other],'')
                CapAssert ($contrast.OnePixelFScore -lt .65) 'The unrelated reserved caption also matched the empty-view words.'
            }
            CapAssert ((CapOwnedText) -ceq '') 'A reserved internal AI action opened the system guide.'
            $report.captionObservations.Add([ordered]@{source=$state;internal=('Alt+'+$letter);expectedNotice=$notices[$letter];glyphMask=$masks[$letter];guideOpened=$false})
        }
        CapOpen $false;Key 0x1b;CapWaitHidden
    }
}
$last=CaptionDigest;$report.captionSourcesUnchanged=$true
foreach($key in $captionFiles.Keys){if($last[$key].sha256 -cne $report.captionInputs[$key].sha256 -or $last[$key].utc -cne $report.captionInputs[$key].utc){$report.captionSourcesUnchanged=$false;throw 'A generated caption guidance input changed.'}}
