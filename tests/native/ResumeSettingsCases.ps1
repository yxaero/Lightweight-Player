# This observer may change settings only in a fresh stage of the fixture-linked executable.
$stage=Split-Path -Parent $exe
$marker=Join-Path $stage 'resume-observer.profile'
$store=Join-Path $stage 'isolated-resume-profile/resume.json'
if((Split-Path -Leaf $exe) -cne 'resume-ui-observer.exe' -or !(Test-Path -LiteralPath $marker -PathType Leaf)){
    throw 'A staged, fixture-linked resume UI observer is required.'
}
$identity=Get-Content -LiteralPath $marker -Raw | ConvertFrom-Json
$provider=(Get-FileHash (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash
if($identity.provider -cne $provider -or $identity.observer -cne $report.playerSha256 -or
    ([Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($exe)) -cnotmatch 'isolated-resume-profile') -or
    (Test-Path -LiteralPath (Split-Path -Parent $store))){throw 'The profile is not an unused isolated observer stage.'}
$report.shippingComparison=$identity.player
$report.isolatedResolver=$provider
function SettingsAction([bool]$enabled,[int]$click=0) {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    try{
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Main menu unavailable.'
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Settings')} 'Settings unavailable.'
        try{WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,422)} 'Waiting for Settings.' 800}
        catch{
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,'Settings')} 'Could not enter Settings.'
            WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,422)} 'Remember positions unavailable.'
        }
        $toggle=[FolderNavigationMenu]::Read($proc.Id,422)
        $clear=[FolderNavigationMenu]::Read($proc.Id,423)
        if(!$toggle.Enabled -or !$clear.Enabled -or $toggle.Checked -ne $enabled){throw 'Unexpected saved-position menu state.'}
        if($click){
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$click,$true)} 'Settings selection failed.'
            WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The Settings action did not complete.'
        }
    }finally{
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'Settings menu remained open.'
    }
}
function CheckProfile([bool]$enabled,[int]$count) {
    WaitFor {
        if(!(Test-Path -LiteralPath $store)){return (!$enabled -and !$count)}
        # Permit the player's atomic rename while observing an older committed file.
        $stream=[IO.File]::Open($store,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
        try{
            $reader=[IO.StreamReader]::new($stream)
            try{$saved=$reader.ReadToEnd()|ConvertFrom-Json}finally{$reader.Dispose()}
        }finally{$stream.Dispose()}
        $saved.enabled -eq $enabled -and $saved.positions.Count -eq $count
    } ("Expected the isolated profile to have enabled="+$enabled+" and entries="+$count+".")
    $samples.Add([ordered]@{expectedEnabled=$enabled;expectedEntries=$count;filePresent=(Test-Path -LiteralPath $store)})
}
function ReopenPicture([int]$minimum,[int]$maximum) {
    CloseOwned
    Launch -ObserveOpening
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    WaitFor {$id=Picture; $id -ge $minimum -and $id -le $maximum} 'Opening picture did not agree with the expected position.' 1600
    if([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause'){Key 0x20}
    WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'} 'Opening transport did not pause.'
    $picture=Picture
    if($picture -lt $minimum -or $picture -gt $maximum){throw 'Opening picture moved outside the observation interval.'}
    $samples.Add([ordered]@{openingPicture=$picture;pts=$frames[$picture].pts_time;rail=[PlayerReviewWindows]::Position($window,$proc.Id);observationMs=$deadline.ElapsedMilliseconds})
}
RunCase 'RESUME-SETTINGS' {
    SettingsAction $false
    if(Test-Path -LiteralPath $store){throw 'Fresh default profile contains a settings file.'}
    Key 0x27
    WaitFor {(Picture) -ge 8} 'Interior position unavailable.'
    ReopenPicture 0 3
    CheckProfile $false 0
    SettingsAction $false 422
    CheckProfile $true 0
    SettingsAction $true
    Key 0x24
    ExpectPicture 0
    Key 0x27
    WaitFor {(Picture) -ge 8} 'Interior position unavailable after enabling.'
    Start-Sleep -Milliseconds 200
    $interior=Picture
    $samples.Add([ordered]@{beforeExitPicture=$interior;pts=$frames[$interior].pts_time;rail=[PlayerReviewWindows]::Position($window,$proc.Id)})
    CloseOwned
    CheckProfile $true 1
    ReopenPicture $interior ($interior+3)
    SettingsAction $true 423
    CheckProfile $true 0
    ReopenPicture 0 3
    SettingsAction $true 422
    CheckProfile $false 0
    Key 0x27
    WaitFor {(Picture) -ge 8} 'Interior position unavailable after disabling.'
    ReopenPicture 0 3
    CheckProfile $false 0
    SettingsAction $false
}
