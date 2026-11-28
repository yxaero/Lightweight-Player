# Focused additional cases for Test-LocalPresentedRange.ps1, using its owned window,
# generated sources, independent reference palettes and real keyboard input.
$report.reviewSteps=[Collections.Generic.List[object]]::new()
function ExpectReviewRate([string]$expected) {
    $caption='Playback speed '+$expected+[char]0xd7
    WaitFor {[PlayerReviewWindows]::ReadRate($window,$proc.Id,$false) -ceq $caption} ("Expected $caption; previously saw '"+[PlayerReviewWindows]::ReadRate($window,$proc.Id,$false)+"'.") 3000
}
function SetReviewSlow {
    Key 0xdc
    foreach($speed in '0.9','0.8','0.7','0.6','0.5','0.4','0.3','0.2','0.1','0.05') {
        Key 0xdb
        ExpectReviewRate $speed
    }
}
function CheckReviewStep([int]$from,[int]$to,[string]$speed) {
    if((Picture) -ne $from){throw "Expected to start the step on picture $from."}
    $vk=if($from -lt $to){0xbe}else{0xbc}
    # STEP-SLOW's deadline is specific to 0.05x. Apply the existing
    # ExpectPicture time budget to the separate ordinary-speed regression.
    $deadline=if($speed -eq '0.05'){2000}else{7000}
    Focus
    $watch=[Diagnostics.Stopwatch]::StartNew()
    [PlayerReviewWindows]::Key($window,$proc.Id,0,$vk)
    $row=[ordered]@{from=$from;to=$to;speed=$speed;deadlineMs=$deadline;observed=-1;ms=0;afterHold=-1;transport='';rate=''}
    $report.reviewSteps.Add($row)
    do {
        $row.observed=Picture
        $row.ms=$watch.ElapsedMilliseconds
        if($row.observed -eq $to){break}
        if($row.observed -ge 0 -and $row.observed -ne $from){throw "Step $from to $to showed unrelated picture $($row.observed)."}
        Start-Sleep -Milliseconds 12
    } while($watch.ElapsedMilliseconds -lt $deadline)
    if($row.observed -ne $to -or $row.ms -gt $deadline){throw "Step $from to $to missed $deadline ms. Last picture $($row.observed) at $($row.ms) ms."}
    Start-Sleep -Milliseconds 140
    $row.afterHold=Picture
    $row.transport=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)
    $row.rate=[PlayerReviewWindows]::ReadRate($window,$proc.Id,$false)
    if($row.afterHold -ne $to -or $row.transport -cne 'Play' -or $row.rate -cne ('Playback speed '+$speed+[char]0xd7)){throw 'A displayed step changed picture, pause state or speed during its hold.'}
}
RunCase 'STEP-SLOW' {
    ExpectRange -1 -1 $false
    SetReviewSlow
    CheckReviewStep 0 1 '0.05'
    CheckReviewStep 1 2 '0.05'
    CheckReviewStep 2 3 '0.05'
    CheckReviewStep 3 2 '0.05'
    CheckReviewStep 2 1 '0.05'
    ExpectRange -1 -1 $false
}
RunCase 'STEP-MARK' {
    SetReviewSlow
    Key 0x49; ExpectRange 0 -1 $false
    CheckReviewStep 0 1 '0.05'
    CheckReviewStep 1 2 '0.05'
    Key 0x4f; ExpectRange 0 2 $false
    CheckReviewStep 2 1 '0.05'
    CheckReviewStep 1 2 '0.05'
    ExpectRange 0 2 $false
    Key 0x4c 1; ExpectRange -1 -1 $false
    Key 0xbe
    $before=Picture
    Key 0x49
    $after=Picture
    ExpectPicture 3
    $seen=Label
    $samples.Add([ordered]@{action='Immediate slow step and In';before=$before;after=$after;range=$seen})
    if($before -lt 0 -or $after -lt 0 -or $seen -cnotin @('Seek',(RangeText $before -1 $false),(RangeText $after -1 $false))){throw "Unsettled marker did not match its visible pictures $before / $after ($seen)."}
    Key 0xdc; ExpectReviewRate '1'
    CheckReviewStep 3 4 '1'
}
RunCase 'STEP-CANCEL' {
    SetReviewSlow
    Key 0x49; ExpectRange 0 -1 $false
    Key 0xbe
    Key 0x57 3
    ExpectRange -1 -1 $false
    OpenFile $fractional 'Generated fractional frame identity'
    $basePalette=$script:palette; $baseFrames=$script:frames
    try {
        $script:palette=$fracPalette; $script:frames=$fracFrames
        StableStart
        # At the default speed a fresh source may never have populated the
        # normally hidden badge. Change speed once to verify this replacement's feedback.
        Key 0xdb; ExpectReviewRate '0.9'
        Key 0xdc; ExpectReviewRate '1'
        Start-Sleep -Milliseconds 450
        ExpectPicture 0
        ExpectRange -1 -1 $false
        CheckReviewStep 0 1 '1'
        Key 0x49; ExpectRange 1 -1 $false
    } finally {$script:palette=$basePalette; $script:frames=$baseFrames}
}
