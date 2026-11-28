Add-Type -Path (Join-Path $PSScriptRoot 'InspectorWindows.cs')
function InfoText { [InspectorWindows]::Text($window,$proc.Id) }
function ExpectInfo([string]$pattern) {
    WaitFor { (InfoText) -match $pattern } ('Expected video information matching '+$pattern) 5500
}
function ExpectHidden { WaitFor { (InfoText) -ceq '' } 'Video information did not close.' }
function InfoMenu([int]$item) {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,$item)} 'Information command missing from the player menu.'
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$item,$true)} 'Could not choose information from the menu.'
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,$item)} 'Menu command did not complete.'
}
function CheckCaps {
    $capsBefore=[InspectorWindows]::GetKeyState(0x14) -band 1
    try{
        $bounds=[InspectorWindows]::VideoBounds($window,$proc.Id)
        $playing=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)
        $focusBefore=[InspectorWindows]::FocusId($window,$proc.Id)
        Focus
        [PlayerReviewWindows]::Press($window,$proc.Id,0,0x14,4)
        ExpectInfo 'H/W|S/W'
        $label=[PlayerReviewWindows]::ButtonName($window,$proc.Id,109)
        if([InspectorWindows]::VideoBounds($window,$proc.Id) -ne $bounds -or
            [InspectorWindows]::FocusId($window,$proc.Id) -ne $focusBefore -or
            $playing -ne [PlayerReviewWindows]::ButtonName($window,$proc.Id,103)){throw 'Compact view changed viewport, transport or focus.'}
        $samples.Add([ordered]@{compact=(InfoText);button=$label;focusBefore=$focusBefore;focusAfter=[InspectorWindows]::FocusId($window,$proc.Id);viewportStable=$true;heldDowns=4})
        Key 0x14;ExpectHidden
    }finally{
        if(([InspectorWindows]::GetKeyState(0x14) -band 1) -ne $capsBefore){Key 0x14}
    }
}
RunCase 'INFO-KEYS' {
    CheckCaps
    Key 0x49 1;ExpectInfo 'H/W|S/W'
    Key 0x20;WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause'} 'Space failed while compact information was visible.'
    Key 0x20;WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'} 'Compact information lost playback focus.'
    Key 0x49 1;ExpectHidden
    InfoMenu 424;ExpectInfo 'Display'
    [void](SeekBetween .48)
    Key 0x09
    WaitFor {[InspectorWindows]::FocusId($window,$proc.Id) -gt 0} 'Tab did not reach a playback control after scrubbing.'
    $focusSteps=[Collections.Generic.List[int]]::new()
    for($attempt=0;$attempt -lt 15 -and [InspectorWindows]::FocusId($window,$proc.Id) -ne 109;$attempt++){
        $from=[InspectorWindows]::FocusId($window,$proc.Id)
        $focusSteps.Add($from)
        Key 0x09
        WaitFor {[InspectorWindows]::FocusId($window,$proc.Id) -ne $from} ('Tab did not move focus from control '+$from) 1500
    }
    $samples.Add([ordered]@{controlTraversal=$focusSteps.ToArray();destination=[InspectorWindows]::FocusId($window,$proc.Id)})
    if([InspectorWindows]::FocusId($window,$proc.Id) -ne 109){throw 'Tab did not reach the decoder button.'}
    Key 0x0d
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,310)} 'Enter did not activate the focused decoder.'
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,310)} 'Decoder menu remained open.'
    Key 0x1b;ExpectHidden
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,383)
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Shortcut editor did not open.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    try{
        WaitFor {[PlayerReviewWindows]::FocusDialogEdit($window,$proc.Id,$dlg,4101)} 'Editor search unavailable.'
        $before=[PlayerReviewWindows]::DialogText($window,$proc.Id,$dlg,4101,'Edit')
        $savedCaps=[InspectorWindows]::GetKeyState(0x14) -band 1
        try{
            [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dlg,0,0x14)
            [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dlg,0,0x58)
            WaitFor {[PlayerReviewWindows]::DialogText($window,$proc.Id,$dlg,4101,'Edit') -cne $before} 'Editor did not receive typed text.'
            ExpectHidden
        }finally{if(([InspectorWindows]::GetKeyState(0x14) -band 1) -ne $savedCaps){[PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dlg,0,0x14)}}
    }finally{[PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'Editor did not close.'
    Key 0x4f 1
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Open dialog unavailable.'
    $picker=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    try{
        WaitFor {[PlayerReviewWindows]::FocusDialogEdit($window,$proc.Id,$picker,0x480)} 'File chooser edit unavailable.'
        $savedCaps=[InspectorWindows]::GetKeyState(0x14) -band 1
        try{
            [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$picker,0,0x14)
            [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$picker,0,0x58)
            WaitFor {[PlayerReviewWindows]::DialogText($window,$proc.Id,$picker,0x480,'Edit') -match 'x'} 'File chooser did not receive normal text.'
            ExpectHidden
        }finally{if(([InspectorWindows]::GetKeyState(0x14) -band 1) -ne $savedCaps){[PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$picker,0,0x14)}}
    }finally{[PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)}
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'Open dialog did not close.'
    Focus
    [InspectorWindows]::ClickVolume($window,$proc.Id)
    WaitFor {[InspectorWindows]::FocusId($window,$proc.Id) -eq 108} 'Pointer focus did not reach the volume slider.'
    $savedCaps=[InspectorWindows]::GetKeyState(0x14) -band 1
    try{
        Key 0x14
        Start-Sleep -Milliseconds 200
        if((InfoText) -ne '' -or [InspectorWindows]::FocusId($window,$proc.Id) -ne 108){throw 'Caps Lock intercepted a pointer-focused control.'}
        $samples.Add([ordered]@{pointerControlFocus=108;capsOpenedInspector=$false})
    }finally{if(([InspectorWindows]::GetKeyState(0x14) -band 1) -ne $savedCaps){Key 0x14}}
    Key 0x1b
    $restored=[InspectorWindows]::VideoBounds($window,$proc.Id)
    Key 0x7a
    WaitFor {[InspectorWindows]::VideoBounds($window,$proc.Id) -ne $restored} 'Fullscreen viewport did not open.'
    $full=[InspectorWindows]::VideoBounds($window,$proc.Id)
    Key 0x49 1;ExpectInfo 'Display'
    if([InspectorWindows]::VideoBounds($window,$proc.Id) -ne $full){throw 'Compact information resized the fullscreen viewport.'}
    Key 0x1b;ExpectHidden
    if([InspectorWindows]::VideoBounds($window,$proc.Id) -ne $full){throw 'Closing information also left fullscreen.'}
    Key 0x1b
    WaitFor {[InspectorWindows]::VideoBounds($window,$proc.Id) -eq $restored} 'Fullscreen did not restore the former viewport.'
    $samples.Add([ordered]@{fullscreenCompact=$true;viewportPreserved=$true;restoredBounds=$restored})
}
RunCase 'INFO-MEDIA' {
    SelectDecodeChoice 312
    WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,109) -match 'S/W'} 'Generated video did not enter software mode.'
    StableStart
    InfoMenu 425
    ExpectInfo 'Stream codec ID\s+h264'
    $fields=InfoText
    if($fields -notmatch '384\s*\u00d7\s*216' -or $fields -notmatch 'S/W' -or $fields -notmatch 'Unknown'){throw 'Actual AVC or unknown output observations were missing.'}
    $samples.Add([ordered]@{source='generated AVC';details=$fields})
    Key 0x49 3;ExpectHidden
    OpenFile $hevc 'Generated HEVC'
    Key 0x49 3;ExpectInfo 'Stream codec ID\s+hevc'
    $samples.Add([ordered]@{source='generated HEVC';details=(InfoText)})
    Key 0x1b;ExpectHidden
    OpenFile $second 'second-source'
    Key 0x49 1;ExpectInfo 'No video'
    if((InfoText) -match 'hevc|h264'){throw 'Audio inherited stale video fields.'}
    Key 0x57 3;ExpectInfo 'No open source'
}
RunCase 'INFO-PRESETS' {
    $stage=Split-Path $exe -Parent
    if((Split-Path $exe -Leaf) -cne 'resume-ui-observer.exe'){throw 'Use the disposable settings build for preset writes.'}
    $marker=Get-Content -LiteralPath (Join-Path $stage 'resume-observer.profile') -Raw | ConvertFrom-Json
    if($marker.observer -ne $report.playerSha256 -or $marker.provider -ne (Get-FileHash (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash -or
       [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($exe)) -cnotmatch 'isolated-resume-profile'){throw 'Wrong disposable settings build.'}
    $report.shippingComparison=$marker.player
    $saved=Join-Path $stage 'isolated-resume-profile/shortcuts.json'
    function ReadGeneratedPreset {
        if(![IO.File]::Exists($saved)){return}
        $share=[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
        $stream=[IO.File]::Open($saved,[IO.FileMode]::Open,[IO.FileAccess]::Read,$share)
        try {
            $reader=[IO.StreamReader]::new($stream)
            try {($reader.ReadToEnd() | ConvertFrom-Json).preset} finally {$reader.Dispose()}
        } finally {$stream.Dispose()}
    }
    function DismissPresetMenu {
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Shortcut menu did not dismiss.'
    }
    function OpenReadyPresetMenu {
        WaitFor {
            Focus
            [FolderNavigationMenu]::Open($window,$proc.Id)
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Keyboard shortcuts')} 'Shortcut submenu unavailable.'
            try {WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,380)} 'Waiting for shortcut submenu.' 650}
            catch {
                WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,'Keyboard shortcuts')} 'Cannot enter shortcut submenu.'
                WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,380)} 'Preset selector unavailable.'
            }
            $playerRow=[FolderNavigationMenu]::Read($proc.Id,380)
            $editorRow=[FolderNavigationMenu]::Read($proc.Id,381)
            if($playerRow.Enabled -and $editorRow.Enabled){return $true}
            # The menu captures enablement at opening. Reopen after the async load or save.
            DismissPresetMenu
            return $false
        } 'The preset selector did not become ready.' 9000
    }
    function AssertActivePreset([int]$id) {
        $other=if($id -eq 380){381}else{380}
        if(![FolderNavigationMenu]::Read($proc.Id,$id).Checked -or [FolderNavigationMenu]::Read($proc.Id,$other).Checked){
            throw "Unexpected preset checkmarks for command $id."
        }
    }
    function SelectPreset([int]$id,[string]$name) {
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$id,$true)} "Cannot select the $name preset."
        WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Preset selection did not dismiss the menu.'
        WaitFor {(ReadGeneratedPreset) -ceq $name} "The $name preset did not persist in the disposable profile."
        OpenReadyPresetMenu
        AssertActivePreset $id
        DismissPresetMenu
    }
    OpenReadyPresetMenu
    AssertActivePreset 380
    DismissPresetMenu
    CheckCaps
    $samples.Add([ordered]@{preset='player';checked=$true;defaultObservedBeforeSwitch=$true})
    OpenReadyPresetMenu
    SelectPreset 381 'editor'
    CheckCaps
    $samples.Add([ordered]@{preset='editor';checked=$true;persisted='editor'})
    OpenReadyPresetMenu
    SelectPreset 380 'player'
    $samples.Add([ordered]@{restoredPreset='player';checked=$true;persisted='player'})
    CloseOwned
    $custom='{"schemaVersion":2,"preset":"player","overrides":{"inspector.toggle":["End","Ctrl+I","Caps Lock"]}}'
    [IO.File]::WriteAllText((Join-Path $stage 'isolated-resume-profile/shortcuts.json'),$custom,[Text.UTF8Encoding]::new($false))
    Launch
    OpenReadyPresetMenu
    DismissPresetMenu
    Key 0x23;ExpectInfo 'Display'
    Key 0x49 3;ExpectInfo 'Stream codec ID'
    $start=[InspectorWindows]::SelectionEnd($window,$proc.Id)
    Key 0x23
    WaitFor {(InfoText) -match 'Stream codec ID' -and [InspectorWindows]::SelectionEnd($window,$proc.Id) -gt $start} 'Custom End intercepted native text navigation.'
    $samples.Add([ordered]@{customEndOpensCompactOnSurface=$true;detailedCaretFrom=$start;detailedCaretTo=[InspectorWindows]::SelectionEnd($window,$proc.Id)})
}
