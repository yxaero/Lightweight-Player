#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run = New-Phase0Run $PrivateDirectory 'handoff-scrub'
$exe = (Get-Phase0LocalItem $Executable).FullName
$stage = Split-Path -Parent $exe
$profile = Get-Content -Raw -LiteralPath (Join-Path $stage 'resume-observer.profile') | ConvertFrom-Json
if ($profile.observer -ne (Get-FileHash -LiteralPath $exe).Hash -or
    $profile.provider -ne (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash) {
    throw 'Use the staged local-settings observer whose identity matches the profile.'
}
$media = Join-Path $run 'generated-scrub.mp4'
$duration = 30
$tools = Open-Phase0Tools $BinDirectory
try {
    $ffmpeg = (Get-Phase0LocalItem (Join-Path $BinDirectory 'ffmpeg.exe')).FullName
    Invoke-Phase0Tool $ffmpeg @('-hide_banner','-loglevel','error','-f','lavfi','-i',
        "color=c=navy:size=384x216:rate=30:duration=$duration",'-c:v','libx264','-preset','veryfast',
        '-g','30','-pix_fmt','yuv420p',$media) | Out-Null
} finally { foreach ($tool in $tools.Values) { $tool.Dispose() } }
Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
Add-Type -Path (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')
Add-Type -Path (Join-Path $PSScriptRoot 'PlayerSurfaceWindows.cs') -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
Add-Type -AssemblyName PresentationFramework
$rows = [Collections.Generic.List[object]]::new()
$record = [ordered]@{ case='HC-SCRUB'; status='NOT_TESTED'; utc=[DateTime]::UtcNow.ToString('o')
    windows=[Environment]::OSVersion.Version.ToString(); player=$profile.player; observer=$profile.observer
    clientAreaAnimation=[System.Windows.SystemParameters]::ClientAreaAnimation
    highContrast=[System.Windows.SystemParameters]::HighContrast
    runtime=(Get-FileHash -LiteralPath (Join-Path $stage 'runtime/mpv.exe')).Hash
    fixture=(Get-FileHash -LiteralPath $media).Hash; durationSeconds=$duration
    test=(Get-FileHash -LiteralPath $PSCommandPath).Hash
    observerWindows=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')).Hash
    acceptance=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-HANDOFF-CORRECTIONS.md')).Hash
    input=$rows }
function Wait-For([scriptblock]$check, [string]$failure, [int]$limit=5000) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        # Windows requires regular in-contact frames, even when a simulated finger stands still.
        if ($keepContact) {
            [void][SeekPreviewWindows]::TouchFromRail($window,$player.Id,$contactX,$false,$contactAbove)
        }
        if (& $check) { return }
        Start-Sleep -Milliseconds 30
    } while ($timer.ElapsedMilliseconds -lt $limit)
    throw $failure
}
function Get-PreviewTime {
    $caption = [SeekPreviewWindows]::Caption($window,$player.Id)
    if ($caption -notmatch '^Preview at (\d+):(\d+)\.(\d{3})$') { return -1000 }
    return 60*[int]$Matches[1] + [int]$Matches[2] + [int]$Matches[3]/1000.0
}
function Move-Rail([bool]$touch, [double]$fraction, [double]$above, [bool]$down=$false) {
    if ($touch) { return [SeekPreviewWindows]::TouchFromRail($window,$player.Id,$fraction,$down,$above) }
    return [SeekPreviewWindows]::MoveMouseFromRail($window,$player.Id,$fraction,$above)
}
$player = $null
$window = [IntPtr]::Zero
$keepContact = $false
try {
    $player = Start-Process -FilePath $exe -ArgumentList ('"'+$media+'"') -WorkingDirectory $stage -PassThru
    Wait-For { $script:window=[PlayerReviewWindows]::MainWindow($player.Id); $window -ne [IntPtr]::Zero } 'The test window did not open.'
    Wait-For { [PlayerReviewWindows]::ActivateExpected($window,$player.Id,$window) } 'The desktop could not give the generated player focus.'
    Wait-For { [PlayerReviewWindows]::ButtonName($window,$player.Id,103) -eq 'Pause' } 'Generated playback did not start.'
    [PlayerReviewWindows]::Key($window,$player.Id,0,0x20)
    Wait-For { [PlayerReviewWindows]::ButtonName($window,$player.Id,103) -eq 'Play' } 'Generated playback did not pause.'
    foreach ($touch in $false,$true) {
        $name = if ($touch) { 'Windows-injected touch' } else { 'mouse' }
        # The second drag starts elsewhere so a stale position cannot satisfy the new test.
        $start = if ($touch) { .23 } else { .37 }
        $end = if ($touch) { .71 } else { .83 }
        $scale = if ($touch) { .25 } else { .5 }
        $above = if ($touch) { 139 } else { 82 }
        [SeekPreviewWindows]::Leave($window,$player.Id)
        Wait-For { [SeekPreviewWindows]::RailVisible($window,$player.Id) } 'The dock did not reveal.'
        $begin = Move-Rail $touch $start 0 $true
        try {
            if (!$touch) { [SeekPreviewWindows]::Button($window,$player.Id,$true) }
            $contactX = $start
            $contactAbove = 0
            $keepContact = $touch
            Wait-For { [Math]::Abs((Get-PreviewTime)-$duration*$begin) -lt .15 } 'Initial preview time disagreed with the rail hit.'
            $initial = Get-PreviewTime
            # Let the first-contact teaching hint disappear before triggering the band-specific hint.
            Wait-For { [SeekPreviewWindows]::VisibleHintWidth($window,$player.Id) -eq 0 } 'The teaching hint did not expire.'
            [void](Move-Rail $touch $start $above)
            $contactAbove = $above
            Wait-For { [SeekPreviewWindows]::VisibleHintWidth($window,$player.Id) -gt 0 } 'The reduced-rate drag did not display its owned hint.'
            $hintWidth = [SeekPreviewWindows]::VisibleHintWidth($window,$player.Id)
            $paint = $null
            try {
                $hint=[SeekPreviewWindows]::VisibleHint($window,$player.Id)
                $ink=[PlayerSurfaceWindows]::Inspect($hint,$player.Id,$null)
                $paint=[ordered]@{darkFraction=$ink.Dark; paleFraction=$ink.Pale}
            } catch {
                # Layered windows may expose geometry while Windows cannot print their alpha surface.
            }
            $stationary = Get-PreviewTime
            if ([Math]::Abs($stationary-$initial) -gt .15) { throw 'Crossing the band changed the preview at fixed X.' }
            $last = Move-Rail $touch $end $above
            $contactX = $end
            $expected = $duration * ($begin + ($last-$begin)*$scale)
            Wait-For { [Math]::Abs((Get-PreviewTime)-$expected) -lt .15 } 'Reduced-rate preview time disagreed with the measured rail coordinates.'
            $preview = Get-PreviewTime
        } finally {
            $keepContact = $false
            if ($touch) { [SeekPreviewWindows]::EndTouch($window,$player.Id,$false) }
            else { [SeekPreviewWindows]::Button($window,$player.Id,$false) }
        }
        Wait-For { [Math]::Abs([PlayerReviewWindows]::Position($window,$player.Id)*$duration/1000.0-$expected) -lt .15 } 'Release did not seek to the previewed position.'
        Wait-For { [SeekPreviewWindows]::VisibleHintWidth($window,$player.Id) -eq 0 } 'The scrub-rate hint did not expire.'
        if ([PlayerReviewWindows]::ButtonName($window,$player.Id,103) -ne 'Play') { throw 'Drag changed the paused transport state.' }
        $rows.Add([ordered]@{ mode=$name; pressedFraction=$begin; movedFraction=$last; verticalDip=$above
            expectedRate=$scale; initial=$initial; afterBandChange=$stationary; expected=$expected; preview=$preview
            released=[PlayerReviewWindows]::Position($window,$player.Id)*$duration/1000.0
            hintVisibleWidthPx=$hintWidth; targetedPaint=$paint; hintExpired=$true; paused=$true })
    }
    $record.status = 'PASS'
} catch {
    $record.status = 'FAIL'
    $record.reason = $_.Exception.GetBaseException().Message
    if ($record.reason -eq 'The desktop could not give the generated player focus.') { $record.status = 'BLOCKED' }
    throw
} finally {
    if ($player -and !$player.HasExited) {
        if ($window -ne [IntPtr]::Zero) { [PlayerReviewWindows]::Close($window,$player.Id) }
        if (!$player.WaitForExit(8000)) { $player.Kill() }
    }
    Write-Phase0Json (Join-Path $run 'scrub.json') $record
    Write-Output $run
}
