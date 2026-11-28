#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$PresetObserver,
    [ValidateSet('ALL','LIST-OPEN','LIST-PANEL','LIST-NAV','LIST-REPLACE','LIST-INPUT','LIST-PRESETS','DROP-CALIBRATION')]
    [string[]]$Cases=@('ALL')
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'explicit-playlist'
$tools=Open-Phase0Tools $BinDirectory
$exe=(Get-Phase0LocalItem $Executable).FullName
$runtime=Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe'
$ship=$exe
$a=[IO.Directory]::CreateDirectory((Join-Path $run 'generated A')).FullName
$b=[IO.Directory]::CreateDirectory((Join-Path $run 'generated B')).FullName
$ref=[IO.Directory]::CreateDirectory((Join-Path $run 'reference')).FullName
$files=[ordered]@{}
$observations=[Collections.Generic.List[object]]::new()
$results=[Collections.Generic.List[object]]::new()
$report=[ordered]@{test='explicit-local-playlist';utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();architecture=$env:PROCESSOR_ARCHITECTURE;launcher=(Get-FileHash -LiteralPath $exe).Hash;runtime=(Get-FileHash -LiteralPath $runtime).Hash;ffmpeg=(Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash;cases=$results;observations=$observations}
$proc=$null
$window=[IntPtr]::Zero
$prefix='Playing  '+[char]0xb7+'  '
function Assert([bool]$ok,[string]$message) {if(!$ok){throw $message}}
function WaitFor([scriptblock]$condition,[string]$message,[int]$timeout=6500) {
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do{if(& $condition){return};Start-Sleep -Milliseconds 55}while($clock.ElapsedMilliseconds -lt $timeout)
    throw $message
}
function Fixture([string]$id,[string]$dir,[string]$name,[string]$rgb,[int]$seconds=40,[string]$title='') {
    if(!$title){$title="Generated playlist picture $id"}
    $path=Join-Path $dir $name
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',"color=c=0x${rgb}:size=384x216:rate=8:duration=$seconds",'-an','-c:v','libx264','-threads','2','-preset','ultrafast','-pix_fmt','yuv420p','-metadata',("title="+$title),$path))
    $files[$id]=[ordered]@{path=$path;leaf=$name;title=$title;rgb=$rgb}
}
function Digest {
    $all=[ordered]@{}
    foreach($id in $files.Keys){
        $item=[IO.FileInfo]::new($files[$id].path)
        $all[$id]=[ordered]@{sha256=(Get-FileHash -LiteralPath $item.FullName).Hash;utc=$item.LastWriteTimeUtc.ToString('o')}
    }
    return $all
}
function Focus {
    WaitFor {([PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window)) -or ([FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id))} 'The identified player did not acquire focus.' 3500
}
function Keys([int]$vk,[int]$mod=0,[int]$downs=1) {
    Focus
    [PlayerReviewWindows]::Press($window,$proc.Id,$mod,$vk,$downs)
}
function EndPlayer {
    if(!$proc){return}
    if(!$proc.HasExited -and $window -ne [IntPtr]::Zero){
        [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        Assert ($proc.WaitForExit(7000)) 'The generated player did not finish closing.'
    }
    $proc.Dispose();$script:proc=$null;$script:window=[IntPtr]::Zero
}
function Launch([string[]]$ids) {
    EndPlayer
    $p=[Diagnostics.ProcessStartInfo]::new();$p.FileName=$exe;$p.WorkingDirectory=Split-Path -Parent $exe;$p.UseShellExecute=$false
    $p.Arguments=(@(foreach($id in $ids){'"'+$files[$id].path+'"'}) -join ' ')
    $script:proc=[Diagnostics.Process]::Start($p)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'The generated player failed to create its main window.'
    Focus
}
function Picture([string]$id) {
    Focus
    $expected=$files[$id]
    $sample=@{value=''}
    $watch=[Diagnostics.Stopwatch]::StartNew()
    try{WaitFor {
        $proc.Refresh()
        if(!$proc.MainWindowTitle.Contains($expected.title)){return $false}
        $sample.value=[SeekPreviewWindows]::Color($window,$proc.Id,$false)
        foreach($index in 0,2,4){
            $actual=[Convert]::ToInt32($sample.value.Substring($index,2),16)
            $target=[Convert]::ToInt32($expected.rgb.Substring($index,2),16)
            if([Math]::Abs($actual-$target) -gt 16){return $false}
        }
        return $true
    } ("The generated embedded title and picture for "+$id+" did not both match.") 6500}catch{
        $proc.Refresh()
        $known=@($files.Keys|Where-Object {$proc.MainWindowTitle.Contains($files[$_].title)})
        $actualPixel=[SeekPreviewWindows]::Color($window,$proc.Id,$false)
        $failure=[ordered]@{missingPicture=$id;actualKnownGeneratedTitle=$known;actualPixel=$actualPixel}
        if(![ExplicitPlaylistWindows]::Visible($window,$proc.Id)){Keys 0x50 1;Start-Sleep -Milliseconds 200}
        if([ExplicitPlaylistWindows]::Visible($window,$proc.Id)){
            $actualRows=@([ExplicitPlaylistWindows]::Rows($window,$proc.Id))
            $failure.currentRows=@(foreach($label in $actualRows){
                $bare=$label
                if($bare.StartsWith($prefix)){$bare=$bare.Substring($prefix.Length)}
                $matches=@($files.Keys|Where-Object {$f=$files[$_];$bare -ceq $f.leaf -or $bare -ceq ($f.leaf+'  '+[char]0xb7+'  '+[IO.Path]::GetDirectoryName($f.path))})
                [ordered]@{generatedCandidates=$matches;playing=$label.StartsWith($prefix)}
            })
        }
        $observations.Add($failure)
        throw
    }
    $observations.Add([ordered]@{picture=$id;expected=$expected.rgb;observed=$sample.value;embeddedTitle=$true;waitMs=$watch.ElapsedMilliseconds})
}
function Panel([bool]$want) {
    if([ExplicitPlaylistWindows]::Visible($window,$proc.Id) -ne $want){Keys 0x50 1}
    WaitFor {[ExplicitPlaylistWindows]::Visible($window,$proc.Id) -eq $want} 'The Playlist control did not toggle.'
    if($want){Assert ([ExplicitPlaylistWindows]::Contained($window,$proc.Id)) 'Playlist bounds exceed the player.'}
}
function Rows([string[]]$ids,[int]$playing) {
    Panel $true
    $expected=@(for($i=0;$i -lt $ids.Count;$i++){
        $f=$files[$ids[$i]];$label=$f.leaf
        if(@($ids | Where-Object {$files[$_].leaf -ceq $f.leaf}).Count -gt 1){$label+='  '+[char]0xb7+'  '+[IO.Path]::GetDirectoryName($f.path)}
        if($i -eq $playing){$label=$prefix+$label}
        $label
    })
    WaitFor {
        $actual=@([ExplicitPlaylistWindows]::Rows($window,$proc.Id))
        if($actual.Count -ne $expected.Count){return $false}
        for($i=0;$i -lt $expected.Count;$i++){if($actual[$i] -cne $expected[$i]){return $false}}
        return $true
    } ('Unexpected ordered native labels/playing indicator for '+($ids -join ',')+' at '+$playing+'.') 4500
    $observations.Add([ordered]@{orderedLabels=$ids;playingIndex=$playing;literalNativeRowsVerified=$true})
}
function Menu([string]$submenu='') {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Ordinary File context menu unavailable.'
    if(!$submenu){return}
    $row=if($submenu -eq 'Keyboard shortcuts'){380}elseif($submenu -eq 'Playback'){419}else{401}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$submenu)} ("Missing submenu "+$submenu)
    try{WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$row)} 'Waiting for submenu.' 650}
    catch{
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,$submenu)} 'Unable to enter the ordinary submenu.'
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$row)} 'Submenu did not expose the expected commands.'
    }
}
function ClickCommand([int]$id){
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$id,$true)} ("Cannot click enabled menu command "+$id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The chosen command did not dismiss its menu.' 2500
}
function Dismiss {
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The player menu did not dismiss.'
}
function Picker([string[]]$ids,[switch]$FromMenu,[switch]$Cancel) {
    if($FromMenu){Menu;ClickCommand 101}else{Keys 0x4f 1}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'The Open media picker did not appear.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Assert ([PlayerReviewWindows]::OwnedDialogTitle($window,$proc.Id,$dlg) -ceq 'Open media') 'Unexpected chooser title.'
    if($Cancel){[PlayerReviewWindows]::DialogButton($window,$proc.Id,$dlg,2)}
    else{
        if($ids.Count -gt 1){
            $folder=[IO.Path]::GetDirectoryName($files[$ids[0]].path)
            [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,($folder+'\'))
            Start-Sleep -Milliseconds 350
            Assert ([PlayerReviewWindows]::Dialog($window,$proc.Id) -eq $dlg) 'The multi-file picker did not browse to the generated folder.'
        }
        $path=if($ids.Count -eq 1){$files[$ids[0]].path}else{(@(foreach($id in $ids){'"'+$files[$id].leaf+'"'}) -join ' ')}
        [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$path)
    }
    Start-Sleep -Milliseconds 370
    if(!$Cancel -and [PlayerReviewWindows]::Dialog($window,$proc.Id) -eq $dlg){[PlayerReviewWindows]::DialogButton($window,$proc.Id,$dlg,1)}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne $dlg} 'The generated selection did not close its picker.'
}
function Oracle([string[]]$ids) {
    $spec=(@(foreach($id in $ids){'"'+$files[$id].leaf+'"'}) -join ' ')
    $order=@(foreach($path in [ExplicitPlaylistWindows]::PickerOrder($a,$spec)){
        $matches=@($ids|Where-Object {$files[$_].path -ceq $path})
        Assert ($matches.Count -eq 1) 'Independent native chooser returned an unexpected file.'
        $matches[0]
    })
    Assert ($ids.Count -eq $order.Count) 'Independent picker did not return the full selection.'
    $observations.Add([ordered]@{nativePickerInput=$ids;independentWindowsReturnOrder=$order})
    return $order
}
function DropPaths([string[]]$paths,[string]$mode='canvas') {
    Focus
    $payload=Join-Path $run 'generated-drop.json'
    [IO.File]::WriteAllText($payload,([ordered]@{playerPid=$proc.Id;hwnd=$window.ToInt64();paths=$paths;mode=$mode}|ConvertTo-Json -Compress))
    $sender=[Diagnostics.ProcessStartInfo]::new()
    $sender.FileName=Join-Path $PSHOME 'powershell.exe';$sender.CreateNoWindow=$true;$sender.UseShellExecute=$false;$sender.RedirectStandardError=$true;$sender.RedirectStandardOutput=$true
    $sender.Arguments='-STA -NoProfile -ExecutionPolicy RemoteSigned -File "'+(Join-Path $PSScriptRoot 'Send-GeneratedPlaylistDrop.ps1')+'" -Payload "'+$payload+'"'
    $child=[Diagnostics.Process]::Start($sender)
    try{
        $errorText=$child.StandardError.ReadToEndAsync()
        $resultText=$child.StandardOutput.ReadToEndAsync()
        if(!$child.WaitForExit(6500)){$child.Kill();$child.WaitForExit();throw 'The dedicated generated shell drag source timed out.'}
        if($child.ExitCode){$message=($errorText.Result -split '[\r\n]')[0];throw ('Generated shell drag failed. '+$message)}
        $observations.Add([ordered]@{dropTarget=$mode;sourceCount=$paths.Count;effectOrReferenceCount=$resultText.Result.Trim()})
    }finally{$child.Dispose()}
    Focus
}
function DropIds([string[]]$ids) {DropPaths @(foreach($id in $ids){$files[$id].path})}
function Case([string]$id,[scriptblock]$body) {
    if('ALL' -notin $Cases -and $id -notin $Cases){return}
    Write-Output ($id+' running')
    try{& $body;$results.Add([ordered]@{id=$id;status='PASS'})}
    catch{
        $lines=@([regex]::Matches($_.ScriptStackTrace,'line (\d+)')|ForEach-Object {$_.Groups[1].Value})
        $results.Add([ordered]@{id=$id;status='FAIL';detail=$_.Exception.GetBaseException().Message;lines=$lines})
        Write-Output ($id+' '+$results[$results.Count-1].detail+' at '+($lines -join ','))
    }finally{EndPlayer}
    Write-Output ($id+' '+$results[$results.Count-1].status)
}
function NavRoute {
    Menu 'Files in this playlist'
    Assert (!([FolderNavigationMenu]::Read($proc.Id,401)).Enabled -and ([FolderNavigationMenu]::Read($proc.Id,402)).Enabled) 'Previous/next endpoint states were incorrect.'
    Dismiss;Keys 0x21;Start-Sleep -Milliseconds 300;Picture 'B2'
    Menu 'Files in this playlist';ClickCommand 402;Picture 'A30'
    Keys 0x22 0 5;Picture 'A2'
    Menu 'Files in this playlist';ClickCommand 401;Picture 'A30'
    Keys 0x21;Picture 'B2'
    Keys 0x22;Picture 'A30';Keys 0x22;Picture 'A2';Keys 0x22;Picture 'special'
    Menu 'Files in this playlist'
    Assert (([FolderNavigationMenu]::Read($proc.Id,401)).Enabled -and !([FolderNavigationMenu]::Read($proc.Id,402)).Enabled) 'Final item allowed wrapping.'
    Dismiss;Keys 0x22;Start-Sleep -Milliseconds 300;Picture 'special'
}
function FullScreen {
    $g=[AspectReviewWindows]::Read($window,$proc.Id)
    return ($g.Window.Left -eq $g.Monitor.Left -and $g.Window.Right -eq $g.Monitor.Right -and $g.Window.Top -eq $g.Monitor.Top -and $g.Window.Bottom -eq $g.Monitor.Bottom)
}
function Notice([string]$id) {
    Launch @($id);Picture $id
    return [FolderNavigationMenu]::CaptionMask($window,$proc.Id)
}
try{
    Fixture 'A2' $a 'C2.mp4' '95372A'
    Fixture 'A10' $a 'C10.mp4' '248A52'
    Fixture 'A30' $a 'C30.mp4' '3165AD'
    Fixture 'special' $a ('C90 '+[char]0x3a9+' & clip.mp4') 'B49A31'
    Fixture 'B2' $b 'C2.mp4' '962B98'
    Fixture 'endA' $b 'E1.mp4' '278992' 2
    Fixture 'endB' $b 'E2.mp4' 'A16427' 2
    Fixture 'missingNotice' $ref 'Missing.mp4' '3165AD' 40 'That playlist file is no longer available.'
    Fixture 'sizeNotice' $ref 'Size.mp4' '3165AD' 40 'Could not open this selection. Try fewer local files.'
    $nested=[IO.Directory]::CreateDirectory((Join-Path $a 'nested')).FullName
    [IO.File]::Copy($files.B2.path,(Join-Path $nested 'C4.mp4'))
    [IO.File]::Copy($files.B2.path,(Join-Path $a 'C0002S03.MP4'))
    [IO.File]::WriteAllText((Join-Path $a 'C0002M01.XML'),'<generated/>')
    $manifest=Join-Path $run 'external.m3u8'
    [IO.File]::WriteAllText($manifest,"#EXTM3U"+[Environment]::NewLine+'https://playlist-observer.invalid/never-open.mp4')
    $unsupported=Join-Path $run 'generated.txt';[IO.File]::WriteAllText($unsupported,'generated')
    $before=Digest
    $report.fixtures=$before
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies System.Drawing.dll
    Add-Type -Path (Join-Path $PSScriptRoot 'AspectReviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'ExplicitPlaylistWindows.cs') -ReferencedAssemblies System.Drawing.dll,System.Windows.Forms.dll
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $cross=@('B2','A30','A2','special')
    if('ALL' -in $Cases -or 'DROP-CALIBRATION' -in $Cases){
        Case 'DROP-CALIBRATION' {
            Launch $cross;Picture 'B2'
            $data=@($files.special.path,$files.A2.path)
            DropPaths $data 'calibrate'
            DropPaths $data 'canvas';Picture 'special';Rows @('special','A2') 0;Panel $false
            DropPaths @($files.A2.path,$files.B2.path) 'owner';Picture 'A2';Rows @('A2','B2') 0
        }
    }
    Case 'LIST-OPEN' {
        $pickerOne=@('A30','A2','special');$first=@(Oracle $pickerOne)
        $pickerTwo=@('A10','A2');$second=@(Oracle $pickerTwo)
        Launch $cross;Picture 'B2';Rows $cross 0;Panel $false
        Picker $pickerOne;Picture $first[0];Rows $first 0;Panel $false
        Picker $pickerTwo -FromMenu;Picture $second[0];Rows $second 0;Panel $false
        Picker @() -Cancel;Picture $second[0];Rows $second 0;Panel $false
        DropIds $cross;Picture 'B2';Rows $cross 0
    }
    Case 'LIST-PANEL' {
        Launch $cross;Picture 'B2'
        $active=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103);Assert ($active -eq 'Pause') 'The generated file did not start playing.'
        Rows $cross 0
        Assert ([ExplicitPlaylistWindows]::Focused($window,$proc.Id,$true)) 'Opening the list did not give it keyboard focus.'
        Assert ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq $active) 'Opening list changed transport.'
        foreach($entry in @(@{key=0x28;row=1},@{key=0x22;row=3},@{key=0x21;row=0},@{key=0x23;row=3},@{key=0x24;row=0})){
            Keys $entry.key
            WaitFor {[ExplicitPlaylistWindows]::Selection($window,$proc.Id) -eq $entry.row} ('The list did not consume key '+$entry.key+'.')
            Picture 'B2'
        }
        WaitFor {[ExplicitPlaylistWindows]::Selection($window,$proc.Id) -eq 0} 'List did not handle Home.'
        Keys 0x23;WaitFor {[ExplicitPlaylistWindows]::Selection($window,$proc.Id) -eq 3} 'End did not select the last row.'
        Keys 0x26;WaitFor {[ExplicitPlaylistWindows]::Selection($window,$proc.Id) -eq 2} 'Up did not browse the third row.'
        Picture 'B2';Rows $cross 0
        Keys 0x0d;Picture 'A2';Rows $cross 2
        [ExplicitPlaylistWindows]::DoubleClickRow($window,$proc.Id,0);Picture 'B2';Rows $cross 0
        Keys 0x1b;WaitFor {![ExplicitPlaylistWindows]::Visible($window,$proc.Id) -and [ExplicitPlaylistWindows]::Focused($window,$proc.Id,$false)} 'Escape did not restore the player keyboard.'
        Keys 0x20;WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'} 'Pause did not settle.'
        Keys 0x7a;WaitFor {FullScreen} 'Fullscreen transition failed.'
        Menu;ClickCommand 403;Rows $cross 0
        Assert ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play') 'Navigation panel resumed a paused file.'
        Keys 0x1b;WaitFor {![ExplicitPlaylistWindows]::Visible($window,$proc.Id)} 'Escape did not dismiss the fullscreen panel.'
        Assert (FullScreen) 'Closing the panel also left fullscreen.'
        Keys 0x1b;WaitFor {!(FullScreen)} 'Surface Escape failed to leave fullscreen.'
        Keys 0x22;Picture 'A30'
        $observations.Add([ordered]@{listHadFocus=$true;restoredAndFullscreen=$true;pausedAndPlayingPreserved=$true;sameBasenamePictures=@('B2','A2','B2')})
    }
    Case 'LIST-NAV' {
        Launch $cross;Picture 'B2';NavRoute
        Launch @('endA','endB');Picture 'endA'
        Menu 'Playback';Assert (!([FolderNavigationMenu]::Read($proc.Id,419)).Checked) 'Whole-file repeat was active during EOF acceptance.';Dismiss
        Start-Sleep -Milliseconds 2800
        $proc.Refresh()
        $middle=if($proc.MainWindowTitle.Contains($files.endA.title)){'endA'}else{'endB'}
        Picture $middle
        if($middle -eq 'endA'){Keys 0x22}
        Picture 'endB';Start-Sleep -Milliseconds 2700;Picture 'endB';Rows @('endA','endB') 1
        Launch @('endA');Picture 'endA';Start-Sleep -Milliseconds 2700;Picture 'endA'
        $observations.Add([ordered]@{intermediateEOF=$middle;finalEOF='endB';singleEOF='endA'})
    }
    Case 'LIST-REPLACE' {
        $notice=Notice 'missingNotice'
        Launch $cross;Picture 'B2';Rows $cross 0;Panel $false
        DropIds @('special','A2');Picture 'special';Rows @('special','A2') 0;Panel $false
        Picker @('A2');Picture 'A2';Keys 0x22;Picture 'A10'
        Keys 0x4f 3;WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'The ordinary folder picker did not open.'
        $dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
        [PlayerReviewWindows]::Submit($window,$proc.Id,$dialog,$a)
        Start-Sleep -Milliseconds 400
        if([PlayerReviewWindows]::Dialog($window,$proc.Id) -eq $dialog){[PlayerReviewWindows]::DialogButton($window,$proc.Id,$dialog,1)}
        WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne $dialog} 'Folder selection failed.'
        Picture 'A2';Rows @('A2','A10','A30','special') 0;Panel $false
        DropIds $cross;Picture 'B2';Rows $cross 0
        $original=$files.A30.path;$missing=$original+'.temporarily-absent'
        [IO.File]::Move($original,$missing)
        try{
            Keys 0x28;Keys 0x0d
            WaitFor {[FolderNavigationMenu]::CaptionMask($window,$proc.Id) -ceq $notice} 'The visible missing-item notice did not match its generated reference.' 2200
            Picture 'B2';Rows $cross 0;Keys 0x23;Keys 0x0d;Picture 'special'
        }finally{[IO.File]::Move($missing,$original)}
        Keys 0x24;Keys 0x0d;DropIds @('A10','A30');Picture 'A10';Start-Sleep -Milliseconds 650;Rows @('A10','A30') 0
        Panel $false
        DropPaths ([string[]](@($files.B2.path)*1000));Keys 0x57 3
        WaitFor {$proc.Refresh();!$proc.MainWindowTitle.Contains('Generated playlist picture')} 'Close did not clear a pending selection.'
        Start-Sleep -Milliseconds 800;Rows @() -1
    }
    Case 'LIST-INPUT' {
        $notice=Notice 'sizeNotice'
        Launch $cross;Picture 'B2';Rows $cross 0;Panel $false
        foreach($invalid in @($manifest,$unsupported,$nested)){
            DropPaths @($invalid);Start-Sleep -Milliseconds 400;Picture 'B2';Rows $cross 0;Panel $false
        }
        $junction=Join-Path $run 'generated-link'
        $created=New-Item -ItemType Junction -Path $junction -Target $nested
        Assert ($created.Attributes -band [IO.FileAttributes]::ReparsePoint) 'Generated test junction missing.'
        DropPaths @($manifest,(Join-Path $junction 'C4.mp4'),$unsupported);Start-Sleep -Milliseconds 400;Picture 'B2';Rows $cross 0;Panel $false
        DropPaths @($manifest,$files.A30.path,$unsupported,$files.B2.path);Picture 'A30';Rows @('A30','B2') 0;Panel $false
        $long=Join-Path $run (('X'*143)+'.mp4')
        [IO.File]::Copy($files.A2.path,$long)
        $unitsPerPath=$long.Length
        $overUnits=[int][Math]::Floor((512*1024)/$unitsPerPath)+1
        Assert ($overUnits -le 4096) 'The generated path does not independently exercise the text bound.'
        foreach($limit in @(@{path=$files.B2.path;n=4097;kind='count'},@{path=$long;n=$overUnits;kind='pathUnits'})){
            DropPaths ([string[]](@($limit.path)*$limit.n))
            WaitFor {[FolderNavigationMenu]::CaptionMask($window,$proc.Id) -ceq $notice} ('Missing visible '+$limit.kind+' bound rejection.') 2400
            Picture 'A30';Rows @('A30','B2') 0;Panel $false
            $observations.Add([ordered]@{bound=$limit.kind;suppliedCount=$limit.n;suppliedPathUnits=($limit.n*$limit.path.Length);previousListRetained=$true;visibleFeedback=$true})
        }
    }
    if($PresetObserver){
        Case 'LIST-PRESETS' {
            $candidate=(Get-Phase0LocalItem $PresetObserver).FullName
            $dir=Split-Path -Parent $candidate
            if(!(Test-Path -LiteralPath (Join-Path $dir 'resume-observer.profile'))){
                $candidate=& (Join-Path $PSScriptRoot 'New-LocalSettingsObserver.ps1') -BuildDirectory $dir -Runtime $runtime -PrivateDirectory $PrivateDirectory
                $dir=Split-Path -Parent $candidate
            }
            $marker=Get-Content -LiteralPath (Join-Path $dir 'resume-observer.profile') -Raw |ConvertFrom-Json
            Assert ((Split-Path $candidate -Leaf) -ceq 'resume-ui-observer.exe' -and $marker.provider -ceq (Get-FileHash (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash -and $marker.observer -ceq (Get-FileHash -LiteralPath $candidate).Hash -and $marker.player -ceq $report.launcher -and !(Test-Path -LiteralPath (Join-Path $dir 'isolated-resume-profile')) -and ([Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($candidate)) -cmatch 'isolated-resume-profile')) 'A fresh verified observer with isolated shortcut settings is required.'
            $script:exe=$candidate
            try{
                foreach($setting in @(380,381)){
                    Launch $cross;Picture 'B2';Menu 'Keyboard shortcuts'
                    if(!([FolderNavigationMenu]::Read($proc.Id,$setting)).Checked){ClickCommand $setting;Start-Sleep -Milliseconds 500;Menu 'Keyboard shortcuts'}
                    Assert ([FolderNavigationMenu]::Read($proc.Id,$setting)).Checked 'Preset did not activate.'
                    Dismiss;NavRoute;EndPlayer
                    $observations.Add([ordered]@{isolatedPreset=$setting;fullNavigationRoute=$true})
                }
                $report.presetObserver=$marker.observer
            }finally{$script:exe=$ship}
        }
    }elseif('ALL' -in $Cases -or 'LIST-PRESETS' -in $Cases){$results.Add([ordered]@{id='LIST-PRESETS';status='NOT_TESTED';detail='A fresh isolated shortcut settings observer was not supplied.'})}
}finally{
    try{EndPlayer}finally{
        foreach($tool in $tools.Values){$tool.Dispose()}
        if($before){
            $after=Digest
            $report.fixturesUnchanged=($before.Count -eq $after.Count -and !(Compare-Object @(foreach($key in $before.Keys){$key+$before[$key].sha256+$before[$key].utc}) @(foreach($key in $after.Keys){$key+$after[$key].sha256+$after[$key].utc})))
        }
        Write-Phase0Json (Join-Path $run 'explicit-playlist.json') $report
        Write-Output $run
    }
}
if(@($results|Where-Object {$_.status -eq 'FAIL'}).Count -or !$report.fixturesUnchanged){throw 'The explicit playlist observer recorded failed cases.'}
