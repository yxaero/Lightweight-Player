# Independent normal-menu and keyboard checks in the generated, foreground-owned test player.
if(!$VideoOnlyControl){throw 'The audio review uses the video-only picture oracle as its original.'}
$audioMovie=Join-Path $run 'generated dual audio.mkv'
$onlyTone=Join-Path $run 'generated one audio.mka'
$audioSubtitle=Join-Path $run 'generated control cue.srt'
[IO.File]::WriteAllText($audioSubtitle,"1`r`n00:00:01,000 --> 00:00:02,000`r`nGenerated subtitle timing reference.`r`n",[Text.UTF8Encoding]::new($false))
$sourceArgs=@('-nostdin','-v','error','-n','-i',$controlMovie,'-f','lavfi','-i','sine=frequency=440:sample_rate=48000:duration=11','-f','lavfi','-i','sine=frequency=880:sample_rate=48000:duration=11','-i',$audioSubtitle,'-map','0:v:0','-map','1:a:0','-map','2:a:0','-map','3:s:0','-c:v','copy','-c:s','srt','-c:a','pcm_s16le','-filter:a','volume=0.06','-disposition:a:0','default','-disposition:a:1','0','-metadata:s:a:0','language=eng','-metadata:s:a:0','title=Amber tone','-metadata:s:a:1','language=deu','-metadata:s:a:1','title=Violet tone','-metadata','title=Generated dual audio',$audioMovie)
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $sourceArgs)
[void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','sine=frequency=660:sample_rate=48000:duration=12','-c:a','pcm_s16le','-filter:a','volume=0.06','-metadata:s:a:0','language=fra','-metadata:s:a:0','title=Green tone','-metadata','title=Generated one audio',$onlyTone))
$probe=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','a','-show_entries','stream=index,codec_name:stream_tags=title,language','-of','json',$audioMovie) | ConvertFrom-Json
if(($probe.streams.tags.title -join ',') -cne 'Amber tone,Violet tone' -or ($probe.streams.tags.language -join ',') -cne 'eng,deu'){throw 'Generated stream identities do not match the intended fixture.'}
function DecodedFrequency([string]$file,[int]$index,[int]$expected,[string]$tag){
    $pcm=Join-Path $run ($tag+'-'+$expected+'.pcm')
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$file,'-map',('0:a:'+$index),'-ss','0.1','-t','1','-ac','1','-ar','48000','-f','s16le',$pcm))
    $bytes=[IO.File]::ReadAllBytes($pcm)
    if($bytes.Length -ne 96000){throw 'The reference decode did not yield one second of mono signed PCM.'}
    $prev=0; $positive=0
    for($i=0;$i -lt $bytes.Length;$i+=2){
        $value=[BitConverter]::ToInt16($bytes,$i)
        if($prev -le 0 -and $value -gt 0){$positive++}
        $prev=$value
    }
    if([Math]::Abs($positive-$expected) -gt 1){throw ('Decoded frequency differed from reference: '+$positive)}
    return $positive
}
$frequencies=@(DecodedFrequency $audioMovie 0 440 'reference';DecodedFrequency $audioMovie 1 880 'reference';DecodedFrequency $onlyTone 0 660 'reference')
$inputs=@($audioMovie,$onlyTone,$audioSubtitle)
$audioInputHashes=@(foreach($p in $inputs){(Get-FileHash -LiteralPath $p).Hash})
$audioInputTimes=@(foreach($p in $inputs){(Get-Item -LiteralPath $p).LastWriteTimeUtc.Ticks})
$audioStates=[Collections.Generic.List[object]]::new()
$report.audio=[ordered]@{generatedHashes=$audioInputHashes;lastWriteUtcTicks=$audioInputTimes;decodedPositiveCrossingsPerSecond=$frequencies;tags=$probe.streams.tags;snapshots=$audioStates}
# Compare the actual runtime's two selected streams at its PCM output. This does not exercise
# the system sound device. Set the track property and check it before releasing pause.
$native=Get-Phase0LocalItem (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')
$runtimeLease=$native.Open('Open','Read','Read')
try {
    $pin=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') | ConvertFrom-Json
    if((Get-FileHash -InputStream $runtimeLease).Hash -cne $pin.exeSha256){throw 'Unexpected runtime in PCM comparison.'}
    $applied=[Collections.Generic.List[object]]::new();$report.audio.nativePcmControl=$applied
    foreach($id in 1..2){
        $lua=Join-Path $run ('audioselect'+$id+'.lua')
        $observer=@'
local target = TARGET_TRACK
local armed = false
mp.register_event("file-loaded",function()
    mp.set_property_number("aid",target)
    mp.set_property_number("audio-delay",0.1)
    armed = true
end)
mp.add_periodic_timer(.02,function()
    if not armed or mp.get_property_number("current-tracks/audio/id") ~= target then return end
    local applied=mp.get_property_number("audio-delay")
    if math.abs(applied-0.1)>0.000001 then return end
    mp.msg.info(string.format("AUDIO_APPLIED %d %.3f",target,applied))
    armed=false
    mp.set_property_number("audio-delay",0)
    mp.set_property_native("pause",false)
end)
'@
        [IO.File]::WriteAllText($lua,$observer.Replace('TARGET_TRACK',[string]$id),[Text.UTF8Encoding]::new($false))
        $wav=Join-Path $run ('runtime-track-'+$id+'.wav')
        $argsForPlayer=@('--no-config','--load-scripts=no',('--script='+$lua),'--terminal=yes','--input-terminal=no','--ytdl=no','--pause','--no-video','--audio-display=no','--ao=pcm',('--ao-pcm-file='+$wav),'--audio-format=s16','--audio-channels=mono','--audio-samplerate=48000','--end=1.5',$audioMovie)
        $out=Invoke-Phase0Tool $native.FullName $argsForPlayer 12000
        if($out -notmatch ('AUDIO_APPLIED '+$id+' 0.100')){throw 'Expected runtime selection and delay were not confirmed.'}
        $hz=DecodedFrequency $wav 0 ($id*440) 'runtime'
        $applied.Add([ordered]@{selectedRuntimeId=$id;readBackDelayMs=100;output='PCM file';positiveCrossingsPerSecond=$hz;sha256=(Get-FileHash -LiteralPath $wav).Hash})
    }
}finally{$runtimeLease.Dispose()}
if('AUDIO-REFERENCE' -in $Only.Split(',')){$cases.Add([ordered]@{id='AUDIO-REFERENCE';status='PASS'})}
function AudioSubmenu([string]$name,[int]$known){
    if([FolderNavigationMenu]::Read($proc.Id,$known)){return}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$name)} ('Missing submenu '+$name) 2400
    try{WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$known)} 'Submenu has not yet opened.' 850}
    catch{
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,$name)} ('Could not enter '+$name)
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$known)} ('Could not read '+$name)
    }
}
function MainPopup {
    Focus; [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Could not open native menu.'
}
function ClosePopup {
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Native menu did not dismiss.'
}
function SubtitleOffset {
    MainPopup
    try{
        AudioSubmenu 'Subtitles' 362; AudioSubmenu 'Timing' 365
        $row=[FolderNavigationMenu]::ReadLabel($proc.Id,'Delay')
        if(!$row -or $row.Text -notmatch '(-?\d+)\s+ms'){throw 'Subtitle offset was unavailable.'}
        return [int]$Matches[1]
    }finally{ClosePopup}
}
function AudioState([string]$stage,[string[]]$names,[int]$selected,[int]$delay,[int]$click=0){
    MainPopup
    try{
        AudioSubmenu 'Audio' 370
        $labels=@();$chosen=@()
        for($i=0;$i -lt 5;$i++){
            $row=[FolderNavigationMenu]::Read($proc.Id,1201+$i)
            if(!$row){break}
            $labels+=@($row.Text)
            if($row.Checked){$chosen+=@($i+1)}
        }
        $delayRow=[FolderNavigationMenu]::ReadLabel($proc.Id,'Audio delay')
        $ms=$null
        if($delayRow -and $delayRow.Text -match '([+-]?\d+)\s+ms'){$ms=[int]$Matches[1]}
        $next=[FolderNavigationMenu]::Read($proc.Id,370)
        $nudge=[FolderNavigationMenu]::Read($proc.Id,372)
        $audioStates.Add([ordered]@{stage=$stage;labels=$labels;selected=$chosen;delayMs=$ms;nextEnabled=$next.Enabled;delayEnabled=$nudge.Enabled;transport=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103);mute=[PlayerReviewWindows]::ButtonName($window,$proc.Id,107);rail=[PlayerReviewWindows]::Position($window,$proc.Id)})
        if($labels.Count -ne $names.Count){throw ('Audio track count differs at '+$stage)}
        for($i=0;$i -lt $names.Count;$i++){if(!$labels[$i].Contains($names[$i])){throw ('Audio label differs at '+$stage)}}
        if($selected -gt 0 -and ($chosen.Count -ne 1 -or $chosen[0] -ne $selected)){throw ('Audio selection differs at '+$stage)}
        if($selected -eq 0 -and $chosen.Count){throw 'Audio row remained checked without a source.'}
        if($next.Enabled -ne ($names.Count -gt 1) -or $nudge.Enabled -ne ($selected -gt 0)){throw ('Audio action availability differs at '+$stage)}
        if($selected -gt 0 -and ($null -eq $ms -or $ms -ne $delay)){throw ("Expected audio delay $delay ms at "+$stage+'; received '+$ms)}
        if($click){
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$click,$true)} ('Audio menu choice unavailable at '+$stage)
            WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The audio action did not dismiss its popup.'
            Start-Sleep -Milliseconds 180
        }
    }finally{ClosePopup}
}
function OpenAudioMovie {
    OpenFile $audioMovie 'Generated dual audio'
    WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,109) -match 'H/W|S/W'} 'Generated movie did not load.'
    StableStart
}
function VerifyAudioInputs {
    for($i=0;$i -lt $inputs.Count;$i++){
        if((Get-FileHash -LiteralPath $inputs[$i]).Hash -cne $audioInputHashes[$i] -or (Get-Item -LiteralPath $inputs[$i]).LastWriteTimeUtc.Ticks -ne $audioInputTimes[$i]){throw 'Generated audio source or cue changed.'}
    }
}
$two=@('Amber tone','Violet tone')
RunCase 'AUDIO-TRACK' {
    OpenAudioMovie
    $before=Picture;$rail=[PlayerReviewWindows]::Position($window,$proc.Id)
    AudioState 'default movie track' $two 1 0 1202
    AudioState 'menu selects second' $two 2 0 1201
    AudioState 'menu selects first' $two 1 0
    Focus; [PlayerReviewWindows]::Press($window,$proc.Id,2,0x4D,6);Start-Sleep -Milliseconds 180
    AudioState 'held Shift+M once' $two 2 0
    Key 0x4D 2;Start-Sleep -Milliseconds 180
    AudioState 'cycle wraps' $two 1 0
    if((Picture) -ne $before -or [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -cne 'Play' -or [Math]::Abs([PlayerReviewWindows]::Position($window,$proc.Id)-$rail) -gt 2){throw 'Track switching disturbed the paused picture or transport.'}
    VerifyAudioInputs
}
RunCase 'AUDIO-DELAY' {
    OpenAudioMovie
    $before=Picture;$muted=[PlayerReviewWindows]::ButtonName($window,$proc.Id,107)
    $sub=SubtitleOffset
    Key 0xDD 3;Start-Sleep -Milliseconds 180
    AudioState 'keyboard later' $two 1 100 371
    AudioState 'menu earlier to zero' $two 1 0 371
    AudioState 'menu earlier negative' $two 1 -100 372
    AudioState 'menu later to zero' $two 1 0
    Key 0xDB 3;Start-Sleep -Milliseconds 180
    AudioState 'keyboard earlier' $two 1 -100 373
    AudioState 'menu reset' $two 1 0
    foreach($keycode in 0xDD,0xDD,0xDB,0xDD,0xDD){Key $keycode 3}
    Start-Sleep -Milliseconds 300
    AudioState 'rapid plus plus minus plus plus' $two 1 300
    Key 0xDC 3;Start-Sleep -Milliseconds 180
    AudioState 'keyboard reset' $two 1 0
    if((SubtitleOffset) -ne $sub -or [PlayerReviewWindows]::ButtonName($window,$proc.Id,107) -cne $muted -or [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -cne 'Play' -or (Picture) -ne $before){throw 'Audio controls changed subtitle timing, mute or paused picture.'}
    VerifyAudioInputs
}
RunCase 'AUDIO-SOURCE' {
    OpenAudioMovie
    Key 0x4D 2;Key 0xDD 3
    # For this audio-only Matroska the pinned demuxer exposes the stream's title as media-title.
    OpenFile $onlyTone 'Green tone'
    WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,109).EndsWith('No video')} 'Audio-only replacement did not load.'
    AudioState 'replacement single stream' @('Green tone') 1 0 372
    AudioState 'audio-only offset' @('Green tone') 1 100
    Key 0xDB 3;Key 0xDD 3
    OpenFile $controlMovie 'Generated frame identity control'
    StableStart
    AudioState 'video without audio' @() 0 0
    Key 0x57 3
    WaitFor {@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0} 'Closing the source retained a playback helper.'
    AudioState 'empty source' @() 0 0
    VerifyAudioInputs
}
