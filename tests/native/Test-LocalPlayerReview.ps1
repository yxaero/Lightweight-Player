#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$PrepareOnly,
    [switch]$CaptureOnly,
    [switch]$LongCueOnly,
    [switch]$InterfaceOnly,
    [switch]$Profiles,
    [switch]$CodecRepair,
    [switch]$CodecOnly,
    [switch]$CodecStatusBranches
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$out=New-Phase0Run $PrivateDirectory 'gui-review'
$movie=Join-Path $out 'review markers.mkv'
$destination=(New-Item -ItemType Directory -Path (Join-Path $out 'captures')).FullName
$external=Join-Path $out 'external review captions.srt'
$tools=Open-Phase0Tools $BinDirectory
$cases=[Collections.Generic.List[object]]::new()
$script:window=[IntPtr]::Zero
$process=$null
$prefsKey='Software\LightweightPlayer\Preview'
$originalFolder=$null
$testPreference=$null
$profileFile=Join-Path $env:LOCALAPPDATA 'LightweightPlayer/Settings/shortcuts.json'
$testProfileHashes=[Collections.Generic.HashSet[string]]::new()
function OpenReview([bool]$WithMovie=$true) {
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.UseShellExecute=$false
    $start.WorkingDirectory=Split-Path -Parent $exe
    $start.FileName=$exe
    if ($WithMovie){$start.Arguments='"'+$movie+'"'}
    $script:process=[Diagnostics.Process]::Start($start)
    $script:window=[IntPtr]::Zero
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt 8 -and $script:window -eq [IntPtr]::Zero) {
        $script:window=[PlayerReviewWindows]::MainWindow($process.Id)
        if ($script:window -eq [IntPtr]::Zero) {Start-Sleep -Milliseconds 100}
    }
    Expect ($script:window -ne [IntPtr]::Zero) 'The launched preview did not create its top-level window.'
    [void][PlayerReviewWindows]::SetForegroundWindow($script:window)
    if (!$WithMovie) {return}
    $timer.Restart()
    while ($timer.Elapsed.TotalSeconds -lt 12 -and (Position) -lt 6) {Start-Sleep -Milliseconds 120}
    Expect ((Position) -ge 6) 'The generated fixture did not begin playing in the preview.'
}
function CloseReview {
    if ($process) {
        if (!$process.HasExited -and $script:window -ne [IntPtr]::Zero){[PlayerReviewWindows]::Close($script:window,$process.Id)}
        if (!$process.WaitForExit(5000)){$process.Kill();$process.WaitForExit()}
        $process.Dispose()
        $script:process=$null
        $script:window=[IntPtr]::Zero
    }
}
function ExpectProfile([string]$Preset,[bool]$Override) {
    $clock=[Diagnostics.Stopwatch]::StartNew()
    while ($clock.Elapsed.TotalSeconds -lt 4) {
        if ([IO.File]::Exists($profileFile)) {
            $data=[IO.File]::ReadAllText($profileFile) | ConvertFrom-Json
            $custom=$data.overrides.PSObject.Properties.Name -contains 'seek.forward.short'
            if ($data.preset -eq $Preset -and $custom -eq $Override) {
                [void]$testProfileHashes.Add((Get-FileHash -LiteralPath $profileFile).Hash)
                Start-Sleep -Milliseconds 300
                return
            }
        }
        Start-Sleep -Milliseconds 70
    }
    throw 'The expected effective profile was not persisted.'
}
function Case([string]$Name,[scriptblock]$Action) {
    try {
        $value=& $Action
        $cases.Add([ordered]@{id=$Name;status='PASS';observation=$value})
    } catch {
        $cases.Add([ordered]@{id=$Name;status='FAIL';observation=$_.Exception.GetBaseException().Message;testLine=$_.InvocationInfo.ScriptLineNumber})
        if ($process -and !$process.HasExited -and $script:window -ne [IntPtr]::Zero) {
            try {[PlayerReviewWindows]::CancelOwnDialog($script:window,$process.Id);Start-Sleep -Milliseconds 220} catch {}
        }
    }
}
function Expect([bool]$Value,[string]$What) { if (!$Value) {throw $What} }
function Key([int]$KeyCode,[int]$Modifiers=0) {
    [PlayerReviewWindows]::Key($script:window,$process.Id,$Modifiers,$KeyCode)
    Start-Sleep -Milliseconds 175
}
function Menu([int]$Id) { [PlayerReviewWindows]::MenuCommand($script:window,$process.Id,$Id) }
function Position { return [PlayerReviewWindows]::Position($script:window,$process.Id) }
function Marker { return [Math]::Round([PlayerReviewWindows]::Marker($script:window,$process.Id),4) }
function Rate {
    $start=Position
    $clock=[Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Milliseconds 2500
    $end=Position
    return [Math]::Round((($end-$start)*0.1)/$clock.Elapsed.TotalSeconds,2)
}
function ChoosePath([string]$Path) {
    $dialog=[IntPtr]::Zero
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt 6 -and $dialog -eq [IntPtr]::Zero) {
        $dialog=[PlayerReviewWindows]::Dialog($script:window,$process.Id)
        if ($dialog -eq [IntPtr]::Zero){Start-Sleep -Milliseconds 50}
    }
    Expect ($dialog -ne [IntPtr]::Zero) 'The owned file chooser did not open.'
    Start-Sleep -Milliseconds 300
    [PlayerReviewWindows]::Submit($script:window,$process.Id,$dialog,$Path)
    Start-Sleep -Milliseconds 600
    if ([PlayerReviewWindows]::Dialog($script:window,$process.Id) -eq $dialog) {
        # Entering an absolute existing folder can navigate first. Confirm that folder without re-entering it.
        [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,1)
        Start-Sleep -Milliseconds 550
    }
    if ([PlayerReviewWindows]::Dialog($script:window,$process.Id) -eq $dialog) {
        [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,2)
        throw 'The generated path was not accepted by the file chooser.'
    }
}
function Capture([bool]$WithSubtitles) {
    $before=@([IO.Directory]::GetFiles($destination,'*.png'))
    if ($WithSubtitles){Key 0x53 3}else{Key 0x53 1}
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do {
        $new=@([IO.Directory]::GetFiles($destination,'*.png') | Where-Object {$_ -notin $before})
        if ($new.Count -eq 1) {return $new[0]}
        Start-Sleep -Milliseconds 80
    } while ($timer.Elapsed.TotalSeconds -lt 7)
    throw 'Exactly one new PNG did not arrive in the selected review folder.'
}
function Picture([string]$Path) {
    $bmp=[Drawing.Bitmap]::new($Path)
    try {
        $l=$bmp.GetPixel(82,100)
        $r=$bmp.GetPixel(306,100)
        $phase=$bmp.GetPixel(350,16)
        $referenceOk=$bmp.Width -eq 384 -and $bmp.Height -eq 216 -and $l.R -gt 195 -and $l.B -gt 195 -and $l.G -lt 55 -and $r.R -lt 55 -and $r.G -gt 190 -and $r.B -gt 190
        $white=0
        for ($y=110;$y -lt 212;$y+=2) {
            for ($x=12;$x -lt 372;$x+=2) {
                $c=$bmp.GetPixel($x,$y)
                if ($c.R -gt 170 -and $c.G -gt 170 -and $c.B -gt 170){$white++}
            }
        }
        return [ordered]@{width=$bmp.Width;height=$bmp.Height;referenceMarkers=$referenceOk;oddFrame=($phase.R -gt 180 -and $phase.G -gt 165 -and $phase.B -lt 85);whiteCueSamples=$white;sha256=(Get-FileHash -LiteralPath $Path).Hash}
    } finally {$bmp.Dispose()}
}
function CueDifference([string]$Clean,[string]$Captioned) {
    $a=[Drawing.Bitmap]::new($Clean); $b=[Drawing.Bitmap]::new($Captioned)
    try {
        $changed=0
        for ($y=110;$y -lt 212;$y++) {
            for ($x=12;$x -lt 372;$x++) {
                $before=$a.GetPixel($x,$y); $after=$b.GetPixel($x,$y)
                if ([Math]::Abs([int]$before.R-[int]$after.R)+[Math]::Abs([int]$before.G-[int]$after.G)+[Math]::Abs([int]$before.B-[int]$after.B) -gt 48){$changed++}
            }
        }
        return $changed
    } finally {$a.Dispose();$b.Dispose()}
}
function EditForward {
    Menu 383; Start-Sleep -Milliseconds 280
    $dialog=[PlayerReviewWindows]::Dialog($script:window,$process.Id)
    [PlayerReviewWindows]::DialogEdit($script:window,$process.Id,$dialog,4101,'seek.forward.short')
    return $dialog
}
function MeasureLongCue([int]$TargetSeconds=30) {
    Key 0x4b; Key 0x24; Key 0xbe; Key 0xbe; Key 0xbe
    # The native track cycle includes Off. Prove the starting track from its expected distinct text raster.
    for ($cycle=0;$cycle -lt 3;$cycle++) {
        $initial=Picture (Capture $true)
        if ($initial.whiteCueSamples -ge 4 -and $initial.whiteCueSamples -le 20){break}
        Key 0x43 2
    }
    Expect ($initial.whiteCueSamples -ge 4 -and $initial.whiteCueSamples -le 20) 'Could not establish the rendered ALPHA cue before the late seek.'
    Key 0x24; Key 0x27 1
    if ($TargetSeconds -eq 74) {
        Key 0x27 1; Key 0x27; Key 0x27
        1..4 | ForEach-Object {Key 0x27 2}
    }
    Start-Sleep -Milliseconds 350
    $start=Position
    $alpha=Picture (Capture $true)
    Key 0x43 2; Start-Sleep -Milliseconds 450
    $beta=Picture (Capture $true)
    $end=Position
    Expect ([Math]::Abs($start-$TargetSeconds*10) -le 2 -and $end -eq $start -and $alpha.whiteCueSamples -ge 4 -and $alpha.whiteCueSamples -le 20 -and $beta.whiteCueSamples -gt 25 -and $alpha.sha256 -ne $beta.sha256) "At $TargetSeconds seconds of the same 80-second cue, the first track had $($alpha.whiteCueSamples) white samples and the next had $($beta.whiteCueSamples) (slider $start/$end)."
    [ordered]@{slider=$start;firstTrackCueSamples=$alpha.whiteCueSamples;nextTrackCueSamples=$beta.whiteCueSamples}
}
function CheckLateOnReopen {
    Key 0x4f 1; ChoosePath $movie
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {Start-Sleep -Milliseconds 100; $p=Position} while (($p -lt 4 -or $p -gt 40) -and $clock.Elapsed.TotalSeconds -lt 8)
    Expect ($p -ge 4 -and $p -le 40) 'Reopening the generated movie did not restart observable playback.'
    MeasureLongCue 74
}
function CodecRows {
    Menu 302; Start-Sleep -Milliseconds 350
    $rows=[PlayerReviewWindows]::MenuRows($script:window,$process.Id)
    [PlayerReviewWindows]::DismissMenu($script:window,$process.Id)
    Start-Sleep -Milliseconds 180
    Expect ($rows -contains 'Update codecs') 'The actual codec settings popup was unavailable.'
    return $rows
}
function ConfirmNotice {
    [PlayerReviewWindows]::ConfirmNotice($script:window,$process.Id)
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {Start-Sleep -Milliseconds 75} while ([PlayerReviewWindows]::Dialog($script:window,$process.Id) -ne [IntPtr]::Zero -and $clock.Elapsed.TotalSeconds -lt 2)
    Expect ([PlayerReviewWindows]::Dialog($script:window,$process.Id) -eq [IntPtr]::Zero) 'The owned confirmation box did not close after Enter.'
}
function WaitCodecNotice {
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {
        $dialog=[PlayerReviewWindows]::Dialog($script:window,$process.Id)
        if ([PlayerReviewWindows]::OwnedDialogTitle($script:window,$process.Id,$dialog) -eq 'Update codecs' -and
            [PlayerReviewWindows]::ActivateExpected($script:window,$process.Id,$dialog)) {
            ConfirmNotice
            return
        }
        Start-Sleep -Milliseconds 90
    } while ($clock.Elapsed.TotalSeconds -lt 9)
    throw 'The expected result dialog did not become the owned, foreground Update codecs window.'
}
function WaitForMainFocus {
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {
        if ([PlayerReviewWindows]::ActivateExpected($script:window,$process.Id,$script:window)){return}
        Start-Sleep -Milliseconds 90
    } while ($clock.Elapsed.TotalSeconds -lt 4)
    throw 'The verified original launcher did not regain foreground focus.'
}
try {
    $alpha=Join-Path $out 'alpha.srt'
    $beta=Join-Path $out 'beta.srt'
    $utf8=[Text.UTF8Encoding]::new($false)
    $cue="1`r`n00:00:00,000 --> 00:01:20,000`r`n"
    [IO.File]::WriteAllText($alpha,$cue+"ALPHA III`r`n",$utf8)
    [IO.File]::WriteAllText($beta,$cue+"BETA WWW WWW WWW`r`n",$utf8)
    [IO.File]::WriteAllText($external,$cue.Replace('00:00:00,000','00:00:00,080')+("EXTERNAL "+[char]0x03A9+" 88888888`r`n"),$utf8)
    $filter="color=c=0x172535:size=384x216:rate=25:duration=100,drawbox=x=70:y=46:w=24:h=124:color=magenta:t=fill,drawbox=x=296:y=42:w=26:h=128:color=cyan:t=fill,drawbox=x=12:y=12:w=30:h=18:color=red:t=fill,drawbox=x=338:y=6:w=24:h=22:color=yellow:t=fill:enable='eq(mod(n,2),1)'"
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-f','srt','-i',$alpha,'-f','srt','-i',$beta,'-map','0:v','-map','1:s','-map','2:s','-c:v','libx264','-threads','2','-preset','ultrafast','-pix_fmt','yuv420p','-c:s','srt','-metadata:s:s:0','language=eng','-metadata:s:s:1','language=fra','-disposition:s:0','default','-disposition:s:1','0',$movie))
    $streams=(Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-show_entries','stream=codec_type,codec_name,width,height:format=duration','-of','json',$movie) | ConvertFrom-Json)
    Expect ($streams.streams.Count -eq 3 -and $streams.streams[0].width -eq 384 -and [double]$streams.format.duration -eq 100) 'Unexpected generated media properties.'
    $report=[ordered]@{kind='generated-local-review';createdUtc=[DateTime]::UtcNow.ToString('o');os=[Environment]::OSVersion.VersionString;
        fixtureSha256=(Get-FileHash -LiteralPath $movie).Hash;externalSrtSha256=(Get-FileHash -LiteralPath $external).Hash;
        harnessSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;windowObserverSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')).Hash;cases=$cases}
    if ($PrepareOnly) {Write-Phase0Json (Join-Path $out 'fixture.json') $report; return $out}
    $exe=(Get-Phase0LocalItem $Executable).FullName
    $report.executableSha256=(Get-FileHash -LiteralPath $exe).Hash
    $report.runtimeSha256=(Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash
    $stockLock=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') | ConvertFrom-Json
    Expect ($report.runtimeSha256 -ceq $stockLock.exeSha256) 'The staged runtime differs from the independently locked component.'
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    Add-Type -AssemblyName System.Drawing
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $existing=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($prefsKey)
    if ($existing) {try {$originalFolder=$existing.GetValue('CaptureFolder',$null)} finally {$existing.Dispose()}}
    if (!$CodecOnly) {
    OpenReview
    if ($InterfaceOnly) {
        Case 'CAMERA-HOTKEY-CHOOSER' {
            Key 0x4b; $prior=Position
            Key 0x57 1
            $clock=[Diagnostics.Stopwatch]::StartNew()
            do {
                Start-Sleep -Milliseconds 100
                $labels=[PlayerReviewWindows]::MenuRows($script:window,$process.Id)
            } while ($labels -notcontains 'Choose a camera' -and $clock.Elapsed.TotalSeconds -lt 6)
            Expect ($labels -contains 'Choose a camera') 'Ctrl+W did not open the camera chooser.'
            [PlayerReviewWindows]::DismissMenu($script:window,$process.Id)
            Start-Sleep -Milliseconds 300
            $after=Position
            Expect ($after -eq $prior -and [PlayerReviewWindows]::ButtonName($script:window,$process.Id,103) -eq 'Play') 'Dismissing the chooser did not preserve the paused file.'
            [ordered]@{chooserObserved=$true;selectedDevice=$false;pausedPositionPreserved=$true}
        }
        Case 'SPEED-BADGE-HIDDEN-DOCK' {
            Key 0xdc; Key 0xdd
            $clock=[Diagnostics.Stopwatch]::StartNew()
            do {
                Start-Sleep -Milliseconds 150
                $dock=$true
                $shown=[PlayerReviewWindows]::VisibleRate($script:window,$process.Id,[ref]$dock)
            } while (($dock -or $shown -cne ('Playback speed 1.1'+[char]0xd7)) -and $clock.Elapsed.TotalSeconds -lt 6)
            Expect (!$dock -and $shown -ceq ('Playback speed 1.1'+[char]0xd7)) 'An independently visible non-1x badge was unavailable while the dock was hidden.'
            Start-Sleep -Milliseconds 500
            $persist=[PlayerReviewWindows]::VisibleRate($script:window,$process.Id,[ref]$dock)
            Expect (!$dock -and $shown -eq $persist) 'The visible rate badge did not persist.'
            Key 0xdc; Start-Sleep -Milliseconds 350
            $reset=[PlayerReviewWindows]::VisibleRate($script:window,$process.Id,[ref]$dock)
            Expect ($reset -eq '') 'The independent badge remained visible after resetting to normal speed.'
            [ordered]@{visibleBadge=$shown;visibleWhileDockHidden=$true;resetHidBadge=$true}
        }
        return [pscustomobject]@{Result=Join-Path $out 'result.json';Cases=$cases}
    }
    if (!$CaptureOnly -and !$LongCueOnly) {
    Case 'DECODE-BUTTON-GENERATED' {
        $initial=[PlayerReviewWindows]::ButtonName($script:window,$process.Id,109)
        Menu 312
        $timer=[Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 120
            $software=[PlayerReviewWindows]::ButtonName($script:window,$process.Id,109)
        } while ($software -notmatch 'S/W.*H\.264' -and $timer.Elapsed.TotalSeconds -lt 7)
        Expect ($software -match 'S/W.*H\.264') 'The decoder button did not report software H.264 on the generated AVC file.'
        [ordered]@{initial=$initial;afterSoftwareSelection=$software;inputCodec=$streams.streams[0].codec_name}
    }
    Case 'TRANSPORT-HOTKEY-RATE' {
        Key 0xdc
        $normal=Rate
        # Keep the original 1.5x independent clock measurement with the owner-selected tenths.
        foreach($increment in 1..5){Key 0xdd; Start-Sleep -Milliseconds 80}
        $increased=Rate
        Key 0xdc
        $reset=Rate
        Expect ($normal -gt .72 -and $normal -lt 1.28 -and $increased -gt 1.29 -and $increased -lt 1.78 -and $reset -gt .72 -and $reset -lt 1.28) "Observed video seconds per wall second: normal=$normal, five increases=$increased, reset=$reset."
        [ordered]@{normal=$normal;fiveIncreases=$increased;reset=$reset}
    }
    Case 'TRANSPORT-SHUTTLE' {
        Key 0x4b; $p=Position; Start-Sleep -Milliseconds 450
        Expect ((Position) -eq $p) 'K did not hold playback.'
        Key 0x4c; Key 0x4c; Key 0x4c
        $shuttle=Rate
        Key 0x4b; $p=Position; Start-Sleep -Milliseconds 450
        Expect ($shuttle -gt 3.35 -and $shuttle -lt 4.65 -and (Position) -eq $p) "Expected 4x followed by pause; measured rate $shuttle."
        [ordered]@{shuttle=$shuttle;pauseStable=$true}
    }
    Case 'FRAME-KEYBOARD-MARKER' {
        Key 0x30 1; Start-Sleep -Milliseconds 300; $fit=Marker
        Key 0xbb 1; Start-Sleep -Milliseconds 250; $zoom=Marker
        Key 0x27 3; Start-Sleep -Milliseconds 250; $pan=Marker
        Key 0x30 1; Start-Sleep -Milliseconds 250; $restore=Marker
        Expect ($zoom -lt $fit-.012 -and $pan -gt $zoom+.008 -and [Math]::Abs($restore-$fit) -lt .008) "Observed normalized marker positions fit=$fit zoom=$zoom pan=$pan restored=$restore."
        [ordered]@{fit=$fit;zoom=$zoom;panRight=$pan;restored=$restore}
    }
    } else {Key 0x4b}
    $script:folderReady=$false
    Case 'CAP-FOLDER-PICKER' {
        Menu 344; ChoosePath $destination
        $selected=[Microsoft.Win32.Registry]::GetValue(('HKEY_CURRENT_USER\'+$prefsKey),'CaptureFolder',$null)
        $script:testPreference=$selected
        Expect ($selected -eq $destination) 'The folder picker did not set the intended generated destination.'
        $script:folderReady=$true
        'Existing generated directory selected through the owned Windows folder picker.'
    }
    if ($script:folderReady) {
        if ($LongCueOnly) {
            Case 'SUB-SWITCH-MID-CUE' {MeasureLongCue}
            Case 'SUB-REOPEN-LATE-CUE' {CheckLateOnReopen}
        } else {
        # Give the Matroska demuxer both embedded packets at the start of their known cue.
        Key 0x4b; Key 0x24; Key 0xbe; Key 0xbe; Key 0xbe
        $script:clean=$null
        $script:sub=$null
        Case 'CAP-CLEAN-PNG' {
            $script:clean=Picture (Capture $false)
            Expect ($script:clean.referenceMarkers -and $script:clean.whiteCueSamples -eq 0) 'Clean output did not match the generated source marker and blank-cue oracle.'
            $script:clean
        }
        Case 'SUB-CAP-RENDER' {
            $script:sub=Picture (Capture $true)
            Expect ($script:sub.referenceMarkers -and $script:sub.whiteCueSamples -gt 4) ("Source markers or visible cue missing; white samples="+$script:sub.whiteCueSamples)
            $script:sub
        }
        Case 'SUB-HIDE-SHOW-CYCLE' {
            Key 0x43; $hidden=Picture (Capture $true)
            Key 0x43; $shown=Picture (Capture $true)
            Key 0x43 2; $next=Picture (Capture $true)
            Expect ($hidden.whiteCueSamples -eq 0 -and $shown.whiteCueSamples -gt 4 -and $next.whiteCueSamples -gt 4 -and $next.sha256 -ne $shown.sha256) "Hidden=$($hidden.whiteCueSamples), shown=$($shown.whiteCueSamples), next=$($next.whiteCueSamples)."
            [ordered]@{hidden=$hidden;shown=$shown;next=$next}
        }
        Case 'SUB-SIZE-RESET' {
            $original=Picture (Capture $true)
            Menu 367; Start-Sleep -Milliseconds 350; $large=Picture (Capture $true)
            Menu 369; Start-Sleep -Milliseconds 350; $restored=Picture (Capture $true)
            Expect ($large.whiteCueSamples -gt $original.whiteCueSamples -and $restored.sha256 -eq $original.sha256) "Cue samples original=$($original.whiteCueSamples) larger=$($large.whiteCueSamples) restored=$($restored.whiteCueSamples)."
            [ordered]@{original=$original;larger=$large;restored=$restored}
        }
        Case 'SUB-SWITCH-MID-CUE' {
            MeasureLongCue
        }
        Case 'SUB-REOPEN-LATE-CUE' {CheckLateOnReopen}
        Key 0x24; Key 0xbe; Key 0xbe; Key 0xbe
        Case 'SUB-EXTERNAL-SRT' {
            $before=Picture (Capture $true)
            Key 0x54 3; ChoosePath $external; Start-Sleep -Milliseconds 350
            $after=Picture (Capture $true)
            Expect ($before.referenceMarkers -and $after.referenceMarkers -and $after.whiteCueSamples -gt 4 -and $after.sha256 -ne $before.sha256) 'No changed cue was rendered after the deliberate external SRT selection.'
            [ordered]@{previous=$before;external=$after}
        }
        Case 'SUB-DELAY-BOUNDARY' {
            Key 0x4b; Key 0x24; Key 0xdc 1
            $atZero=Picture (Capture $true)
            Key 0xdb 1; $earlier=Picture (Capture $true)
            Key 0xdc 1; $restoredZero=Picture (Capture $true)
            Key 0xbe; Key 0xbe; Key 0xbe
            $at120=Picture (Capture $true)
            Key 0xdd 1; $later=Picture (Capture $true)
            Key 0xdc 1; $restored120=Picture (Capture $true)
            $counts=@($atZero.whiteCueSamples,$earlier.whiteCueSamples,$restoredZero.whiteCueSamples,$at120.whiteCueSamples,$later.whiteCueSamples,$restored120.whiteCueSamples)
            Expect ($counts[0] -eq 0 -and $counts[1] -gt 4 -and $counts[2] -eq 0 -and $counts[3] -gt 4 -and $counts[4] -eq 0 -and $counts[5] -gt 4) ("Unexpected cue visibility around 80 ms at zero and three 25 fps steps: "+($counts -join ','))
            [ordered]@{zero=$counts[0];zeroWithMinus100ms=$counts[1];zeroReset=$counts[2];afterThreeSteps=$counts[3];withPlus100ms=$counts[4];stepsReset=$counts[5]}
        }
        Case 'CAP-FRAME-STEP' {
            Key 0x4b; Key 0x24
            $zero=Picture (Capture $false)
            Key 0xbe; $first=Picture (Capture $false)
            Key 0xbe; $second=Picture (Capture $false)
            Expect (!$zero.oddFrame -and $first.oddFrame -and !$second.oddFrame -and $zero.referenceMarkers -and $first.referenceMarkers -and $second.referenceMarkers) 'The encoded 25 fps odd-frame marker did not match the first three GUI captures.'
            [ordered]@{firstThreeOddMarkers=@($zero.oddFrame,$first.oddFrame,$second.oddFrame)}
        }
        Case 'CAP-KEY-REPEAT' {
            $before=@([IO.Directory]::GetFiles($destination,'*.png'))
            [PlayerReviewWindows]::Press($script:window,$process.Id,1,0x53,8)
            Start-Sleep -Milliseconds 900
            $files=@([IO.Directory]::GetFiles($destination,'*.png') | Where-Object {$_ -notin $before})
            Expect ($files.Count -eq 1) "Eight S keydowns before keyup produced $($files.Count) files."
            [ordered]@{keydownsBeforeKeyup=8;newFiles=$files.Count}
        }
        Case 'SUB-FONT-REPLACE' {
            Key 0x27
            $video=Capture $false
            $before=Picture (Capture $true)
            Menu 368; Start-Sleep -Milliseconds 450
            $dialog=[PlayerReviewWindows]::Dialog($script:window,$process.Id)
            [PlayerReviewWindows]::ChooseFont($script:window,$process.Id,$dialog,'Courier New')
            $modal=[Diagnostics.Stopwatch]::StartNew()
            do {Start-Sleep -Milliseconds 110} while ([PlayerReviewWindows]::Dialog($script:window,$process.Id) -ne [IntPtr]::Zero -and $modal.Elapsed.TotalSeconds -lt 3)
            if ([PlayerReviewWindows]::Dialog($script:window,$process.Id) -ne [IntPtr]::Zero) {
                throw ('The replacement font chooser did not close: '+[PlayerReviewWindows]::FontWarning($script:window,$process.Id,$dialog))
            }
            Start-Sleep -Milliseconds 300
            $changedFile=Capture $true
            $after=Picture $changedFile
            $visiblePixels=CueDifference $video $changedFile
            Menu 369; Start-Sleep -Milliseconds 350
            $restored=Picture (Capture $true)
            Expect ($visiblePixels -gt 10 -and $before.sha256 -ne $after.sha256 -and $restored.sha256 -eq $before.sha256) "Choosing Courier New did not produce a distinct restorable cue; $visiblePixels changed cue-region pixels."
            [ordered]@{default=$before;courierNew=$after;changedCuePixels=$visiblePixels;restored=$restored}
        }
        }
    } else {
        foreach ($id in 'CAP-CLEAN-PNG','SUB-CAP-RENDER','SUB-HIDE-SHOW-CYCLE','SUB-SIZE-RESET','SUB-FONT-REPLACE','SUB-EXTERNAL-SRT','SUB-DELAY-BOUNDARY','CAP-FRAME-STEP','CAP-KEY-REPEAT') {$cases.Add([ordered]@{id=$id;status='BLOCKED';observation='The isolated destination picker did not complete.'})}
    }
    if ($Profiles -and ![IO.File]::Exists($profileFile)) {
        Case 'PRESET-RELAUNCH' {
            Menu 381; ExpectProfile 'editor' $false
            CloseReview; OpenReview
            Key 0x4b; Key 0x24
            Key 0x27; $frame=Position
            Key 0x27 1; $seek=Position
            Menu 380; ExpectProfile 'player' $false
            Key 0x24; Key 0x27; $plain=Position
            Expect ($frame -le 2 -and $seek -ge 48 -and $seek -le 52 -and $plain -ge 48 -and $plain -le 52) "Slider units on 100 s fixture: Editor right=$frame Ctrl+right=$seek; Player right=$plain."
            [ordered]@{editorRight=$frame;editorCtrlRight=$seek;playerRight=$plain;unitsPerSecond=10}
        }
        Case 'KEYS-IMPORT-REJECT' {
            $valid=Join-Path $out 'review keys.json'
            $invalid=Join-Path $out 'duplicate keys.json'
            [IO.File]::WriteAllText($valid,'{"schemaVersion":2,"preset":"player","overrides":{"seek.forward.short":["F8"],"seek.backward.short":[],"future.review":["F12"]}}',$utf8)
            [IO.File]::WriteAllText($invalid,'{"schemaVersion":2,"preset":"player","overrides":{"seek.forward.short":["K"]}}',$utf8)
            Menu 382; ChoosePath $valid; ExpectProfile 'player' $true
            Key 0x24; Key 0x77; $custom=Position; Key 0x27; Key 0x25; $old=Position
            $before=(Get-FileHash -LiteralPath $profileFile).Hash
            Menu 382; ChoosePath $invalid
            $modal=[PlayerReviewWindows]::Dialog($script:window,$process.Id)
            if ($modal -eq [IntPtr]::Zero) {Start-Sleep -Milliseconds 400; $modal=[PlayerReviewWindows]::Dialog($script:window,$process.Id)}
            Expect ($modal -ne [IntPtr]::Zero) 'The conflicting profile did not produce a validation dialog.'
            ConfirmNotice
            Start-Sleep -Milliseconds 200
            Key 0x24; Key 0x77; $after=Position
            Expect ($custom -ge 48 -and $custom -le 52 -and $old -eq $custom -and $after -ge 48 -and $after -le 52 -and (Get-FileHash -LiteralPath $profileFile).Hash -eq $before) 'The custom, unbound or rejection behavior changed unexpectedly.'
            [ordered]@{importedF8=$custom;oldArrows=$old;afterRejectionF8=$after;sourceSha256=(Get-FileHash -LiteralPath $valid).Hash;rejectionPreservedBytes=$true}
        }
        Case 'EDITOR-REASSIGN-RESTORE' {
            $dialog=EditForward
            $current=[PlayerReviewWindows]::DialogText($script:window,$process.Id,$dialog,4104,'Edit')
            $default=[PlayerReviewWindows]::DialogText($script:window,$process.Id,$dialog,4103,'Static')
            Expect ($current -eq 'F8' -and $default -match 'Right') 'The selected command did not show its imported and preset bindings.'
            [PlayerReviewWindows]::DialogEdit($script:window,$process.Id,$dialog,4104,'K')
            [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,1)
            Start-Sleep -Milliseconds 130
            $errorText=[PlayerReviewWindows]::DialogText($script:window,$process.Id,$dialog,4107,'Static')
            Expect ($errorText.Length -gt 8) 'The editor did not describe the occupied K chord.'
            [PlayerReviewWindows]::DialogEdit($script:window,$process.Id,$dialog,4104,'F9')
            [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,1)
            Start-Sleep -Milliseconds 500
            ExpectProfile 'player' $true
            Key 0x24; Key 0x77; $old=Position; Key 0x78; $new=Position
            $dialog=EditForward
            [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,4105)
            Start-Sleep -Milliseconds 110
            Expect ([PlayerReviewWindows]::DialogText($script:window,$process.Id,$dialog,4104,'Edit') -eq '') 'Clear did not remove the binding from the draft.'
            [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,2)
            Start-Sleep -Milliseconds 200
            Key 0x24; Key 0x78; $cancelled=Position
            $dialog=EditForward
            [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,4106)
            Start-Sleep -Milliseconds 110
            [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dialog,1)
            Start-Sleep -Milliseconds 300
            ExpectProfile 'player' $false
            Key 0x24; Key 0x27; $restored=Position
            Expect ($old -le 1 -and $new -ge 48 -and $new -le 52 -and $cancelled -eq $new -and $restored -eq $new) "Expected F8 removed, F9 active through cancel and Right restored: $old, $new, $cancelled, $restored."
            [ordered]@{previousKey=$current;presetKey=$default;conflictVisible=$true;oldKeyPosition=$old;assignedKeyPosition=$new;cancelPreserves=$cancelled;restoreDefault=$restored}
        }
    } elseif ($Profiles) {
        $cases.Add([ordered]@{id='PRESET-RELAUNCH';status='BLOCKED';observation='An existing shortcut configuration was present on the interactive account.'})
    }
    }
    if ($CodecRepair -or $CodecOnly) {
        CloseReview
        $stock=Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe'
        $isolated=(New-Item -ItemType Directory -Path (Join-Path $out 'repair')).FullName
        [void](New-Item -ItemType Directory -Path (Join-Path $isolated 'runtime'))
        $localExe=Join-Path $isolated 'Lightweight Player.exe'
        [IO.File]::Copy($exe,$localExe)
        $exe=$localExe
        OpenReview $false
        if ($CodecOnly -and $env:ASAN_OPTIONS -match 'halt_on_error=1') {
            $asan=@($process.Modules | Where-Object {$_.ModuleName -ieq 'libclang_rt.asan_dynamic-x86_64.dll'})
            Expect ($asan.Count -eq 1) 'The expected ASan runtime was not observed in the actual launcher process.'
            $report.instrumentation=[ordered]@{asanOptions=$env:ASAN_OPTIONS;loadedAsanDllSha256=(Get-FileHash -LiteralPath $asan[0].FileName).Hash}
        }
        Case 'CODEC-REPAIR-GUI' {
            Start-Sleep -Milliseconds 450
            $missing=CodecRows
            Expect ($missing -contains 'Installed component missing') 'Codec settings did not identify a missing runtime in the isolated stage.'
            Menu 303; ChoosePath $stock
            $target=Join-Path $isolated 'runtime/mpv.exe'
            $clock=[Diagnostics.Stopwatch]::StartNew()
            while (![IO.File]::Exists($target) -and $clock.Elapsed.TotalSeconds -lt 8){Start-Sleep -Milliseconds 100}
            Expect ([IO.File]::Exists($target)) 'Repair did not install the chosen runtime.'
            $repaired=(Get-FileHash -LiteralPath $target).Hash
            Expect ($repaired -eq $report.runtimeSha256) 'Installed runtime hash differs from the pinned normal stage.'
            WaitCodecNotice
            Menu 390; Start-Sleep -Milliseconds 800
            $rows=CodecRows
            Expect (@($rows|Where-Object {$_ -like 'Installed and verified*'}).Count -eq 1) 'The repaired runtime did not reach a verified status in the same launcher.'
            WaitForMainFocus
            Key 0x4f 1; ChoosePath $movie
            $clock.Restart()
            while ((Position) -lt 7 -and $clock.Elapsed.TotalSeconds -lt 9){Start-Sleep -Milliseconds 120}
            Expect ((Position) -ge 7) 'Generated movie did not progress after same-session repair.'
            $child=@(Get-CimInstance Win32_Process -Filter ('ParentProcessId='+$process.Id) | Where-Object {$_.Name -ieq 'mpv.exe' -and $_.ExecutablePath -ieq $target})
            Expect ($child.Count -eq 1) 'The independently observed active child was not the repaired local image.'
            [ordered]@{missingInitially=$true;verifiedInSameLauncher=$true;imageSha256=$repaired;progressSlider=(Position);repairedImageActive=$true}
        }
        Case 'CODEC-REJECT-GUI' {
            Menu 303; ChoosePath $localExe
            WaitCodecNotice
            $rows=CodecRows
            $before=Position; Start-Sleep -Milliseconds 850; $after=Position
            $preserved=(Get-FileHash -LiteralPath (Join-Path $isolated 'runtime/mpv.exe')).Hash -eq $report.runtimeSha256
            Expect (@($rows | Where-Object {$_ -like 'Installed and verified*'}).Count -eq 1 -and $preserved -and $after -gt $before) 'The rejected file did not leave an accurately verified, running installation.'
            [ordered]@{invalidSelected=$true;originalRuntimePreserved=$preserved;progressAfterRejection=$after-$before}
        }
        if ($CodecStatusBranches) {
            . (Join-Path $PSScriptRoot 'CodecStatusCases.ps1')
        }
        if ($CodecOnly -and $report.instrumentation) {
            [PlayerReviewWindows]::Close($script:window,$process.Id)
            Expect ($process.WaitForExit(10000)) 'The instrumented launcher did not exit after WM_CLOSE.'
            $report.instrumentation.exitCode=$process.ExitCode
            Expect ($process.ExitCode -eq 0) 'The instrumented launcher returned an error exit code.'
        }
    }
} catch {
    $cases.Add([ordered]@{id='REVIEW-HARNESS';status='BLOCKED';observation=$_.Exception.GetBaseException().Message})
    if (!$report) {throw}
} finally {
    foreach($handle in $tools.Values){$handle.Dispose()}
    CloseReview
    if ([IO.File]::Exists($profileFile) -and $testProfileHashes.Contains((Get-FileHash -LiteralPath $profileFile).Hash)) {[IO.File]::Delete($profileFile)}
    if ($null -ne $testPreference) {
        $settings=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($prefsKey,$true)
        if ($settings) {
            try {
                if ($settings.GetValue('CaptureFolder',$null) -eq $testPreference) {
                    if ($null -eq $originalFolder) {$settings.DeleteValue('CaptureFolder',$false)}
                    else {$settings.SetValue('CaptureFolder',$originalFolder,[Microsoft.Win32.RegistryValueKind]::String)}
                }
            } finally {$settings.Dispose()}
        }
    }
    if (!$PrepareOnly -and $report){Write-Phase0Json (Join-Path $out 'result.json') $report}
}
if (!$PrepareOnly) {
    [pscustomobject]@{Result=Join-Path $out 'result.json';Cases=$cases}
}
