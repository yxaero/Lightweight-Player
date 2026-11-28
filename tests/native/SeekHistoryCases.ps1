# Generated-only observations in Test-LocalPresentedRange.ps1's owned player.
# Read actual displayed picture identity separately from the native rail.
function HistorySnapshot([string]$action) {
    $id=Picture
    if($id -lt 0){throw "Could not identify the displayed picture after $action."}
    $value=[ordered]@{action=$action;picture=$id;pts=$frames[$id].pts_time;rail=[PlayerReviewWindows]::Position($window,$proc.Id);button=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)}
    $samples.Add($value)
    return $value
}
function HistoryPosition([string]$action,$expected) {
    WaitFor {(Picture) -eq $expected.picture} ("After $action the expected picture was "+$expected.picture+'; last picture '+(Picture)+'.') 4000
    Start-Sleep -Milliseconds 140
    $found=HistorySnapshot $action
    if($found.button -cne 'Play' -or $found.picture -ne $expected.picture -or [Math]::Abs($found.rail-$expected.rail) -gt 2){
        throw "After $action, expected paused picture $($expected.picture) and rail $($expected.rail), saw $($found.picture) and $($found.rail) ($($found.button))."
    }
}
function HistoryChanged([string]$action,$previous) {
    WaitFor {$seen=Picture; $seen -ge 0 -and $seen -ne $previous.picture} ("The picture did not change after $action.") 4000
    Start-Sleep -Milliseconds 180
    $found=HistorySnapshot $action
    if($found.picture -eq $previous.picture -or $found.button -cne 'Play'){throw "The explicit seek $action did not settle."}
    return $found
}
function HistoryHover([double]$fraction) {
    [void][SeekPreviewWindows]::Hover($window,$proc.Id,$fraction)
}
RunCase 'HISTORY-KEYS' {
    $origin=HistorySnapshot 'paused original'
    Key 0x27 2; $first=HistoryChanged 'Shift+Right once' $origin
    Key 0x27; $second=HistoryChanged 'Right once' $first
    Key 0x5a 1; HistoryPosition 'first Ctrl+Z' $first
    Key 0x5a 1; HistoryPosition 'second Ctrl+Z' $origin
    Key 0x59 1; HistoryPosition 'Ctrl+Y' $first
    Key 0x5a 3; HistoryPosition 'Ctrl+Shift+Z' $second
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,383)
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'The shortcut editor did not open.'
    $dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    try {
        WaitFor {[PlayerReviewWindows]::FocusDialogEdit($window,$proc.Id,$dialog,4101)} 'The visible native search field was unavailable.'
        Start-Sleep -Milliseconds 120
        $initial=[PlayerReviewWindows]::DialogText($window,$proc.Id,$dialog,4101,'Edit')
        [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dialog,0,0x58)
        WaitFor {[PlayerReviewWindows]::DialogText($window,$proc.Id,$dialog,4101,'Edit') -cne $initial} 'Typing X did not change the ordinary editor field.'
        [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dialog,1,0x5a)
        WaitFor {[PlayerReviewWindows]::DialogText($window,$proc.Id,$dialog,4101,'Edit') -ceq $initial} 'Ctrl+Z was not handled by the native edit field.'
        [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dialog,1,0x59)
    } finally {[PlayerReviewWindows]::DialogButton($window,$proc.Id,$dialog,2)}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'The editor did not close.'
    HistoryPosition 'native editor undo and redo leave playback unchanged' $second
    Key 0x20
    WaitFor {(Picture) -gt $second.picture} 'Playback did not advance after the redone seek.'
    Key 0x5a 1
    WaitFor {(Picture) -eq $first.picture -and [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ceq 'Pause'} 'Undo during playback failed to restore the first seek and stay playing.' 4000
    [void](HistorySnapshot 'Ctrl+Z while playing')
    WaitFor {(Picture) -eq ($first.picture+1)} 'Undo interrupted playback.'
}
RunCase 'HISTORY-BRANCH' {
    $origin=HistorySnapshot 'branch original'
    Key 0x27 2; $first=HistoryChanged 'branch first seek' $origin
    Key 0x27; $old=HistoryChanged 'branch old destination' $first
    Key 0x5a 1; HistoryPosition 'undo before branch' $first
    [void](SeekBetween .79); $fresh=HistoryChanged 'branch new destination' $first
    if($fresh.picture -eq $old.picture){throw 'The generated old and new branches are indistinguishable.'}
    Key 0x59 1; HistoryPosition 'redo on discarded branch' $fresh
    Key 0xbe; ExpectPicture ($fresh.picture+1)
    Key 0x5a 1; HistoryPosition 'undo after frame step' $first
    Key 0x5a 1; HistoryPosition 'undo to branch origin' $origin
    Key 0x5a 1; HistoryPosition 'undo exhausted history' $origin
    Key 0x49; ExpectRange $origin.picture -1 $false
    Key 0x27; $markedOut=HistoryChanged 'seek and set Out' $origin
    Key 0x4f; ExpectRange $origin.picture $markedOut.picture $false
    Key 0x49 2; HistoryPosition 'Go to In' $origin
    Key 0x5a 1; HistoryPosition 'undo Go to In' $markedOut
    Key 0x59 1; HistoryPosition 'redo Go to In' $origin
    Key 0x4f 2; HistoryPosition 'Go to Out' $markedOut
    Key 0x5a 1; HistoryPosition 'undo Go to Out' $origin
}
RunCase 'HISTORY-SCRUB' {
    $origin=HistorySnapshot 'before rail drag'
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    WaitFor {[SeekPreviewWindows]::RailVisible($window,$proc.Id)} 'The actual seek rail was unavailable.'
    HistoryHover .16
    [SeekPreviewWindows]::Button($window,$proc.Id,$true)
    try {
        foreach($fraction in .31,.68,.53) {
            HistoryHover $fraction
            Start-Sleep -Milliseconds 125
            if((Picture) -ne $origin.picture){throw 'A drag preview committed an intermediate seek before release.'}
        }
    } finally {[SeekPreviewWindows]::Button($window,$proc.Id,$false)}
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    $released=HistoryChanged 'mouse release' $origin
    Key 0x5a 1; HistoryPosition 'one undo after a continuous drag' $origin
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    WaitFor {[SeekPreviewWindows]::RailVisible($window,$proc.Id)} 'The rail was unavailable for a cancelled contact.'
    HistoryHover .15
    [void][SeekPreviewWindows]::TouchRail($window,$proc.Id,.15,$true)
    try {
        Start-Sleep -Milliseconds 30
        [void][SeekPreviewWindows]::TouchRail($window,$proc.Id,.81,$false)
        Start-Sleep -Milliseconds 150
    } finally {[SeekPreviewWindows]::EndTouch($window,$proc.Id,$true)}
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    HistoryPosition 'cancelled drag' $origin
    Key 0x59 1; HistoryPosition 'redo released position after cancelled drag' $released
}
RunCase 'HISTORY-SOURCE' {
    $origin=HistorySnapshot 'old source origin'
    Key 0x27; $jump=HistoryChanged 'old source seek' $origin
    Key 0x5a 1; Key 0x57 3
    WaitFor {$proc.Refresh();$proc.MainWindowTitle -ceq 'Lightweight Player'} 'Close did not clear the old source.'
    Key 0x59 1; Key 0x5a 1
    OpenFile $fractional 'Generated fractional frame identity'
    $basePalette=$script:palette; $baseFrames=$script:frames
    try {
        $script:palette=$fracPalette; $script:frames=$fracFrames
        # Do not use Home here; the replacement must have no previous explicit seek.
        if([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ceq 'Pause'){Key 0x20}
        WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ceq 'Play'} 'Replacement did not pause.'
        Start-Sleep -Milliseconds 350
        $fresh=HistorySnapshot 'new original without any seek'
        Key 0x5a 1; HistoryPosition 'empty undo on replacement' $fresh
        Key 0x59 1; HistoryPosition 'empty redo on replacement' $fresh
        Key 0x27; $after=HistoryChanged 'replacement first explicit seek' $fresh
        Key 0x5a 1; HistoryPosition 'replacement first undo' $fresh
    } finally {$script:palette=$basePalette; $script:frames=$baseFrames}
}
