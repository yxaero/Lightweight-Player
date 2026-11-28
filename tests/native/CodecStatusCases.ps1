# Supplement to Test-LocalPlayerReview.ps1 -CodecOnly. Both installations are
# fresh children of this test's private, unique output directory.
Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies System.Drawing.dll
Add-Type -Path (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')
$report.codecAcceptanceSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-CODEC-STATUS.md')).Hash
$report.codecBranchesObserverSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'CodecStatusCases.ps1')).Hash
function Wait-CodecUi([scriptblock]$test,[string]$message,[int]$limit=5000) {
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do {if(& $test){return};Start-Sleep -Milliseconds 55} while($timer.ElapsedMilliseconds -lt $limit)
    throw $message
}
function Open-CodecPicker {
    WaitForMainFocus
    Menu 302
    Wait-CodecUi {$null -ne [FolderNavigationMenu]::Read($process.Id,303)} 'Install or repair was absent from the ordinary settings menu.'
    Expect ([FolderNavigationMenu]::PointAt($script:window,$process.Id,303,$true)) 'The local install action could not be clicked.'
    Wait-CodecUi {[PlayerReviewWindows]::Dialog($script:window,$process.Id) -ne [IntPtr]::Zero} 'The local codec file chooser did not open.'
    return [PlayerReviewWindows]::Dialog($script:window,$process.Id)
}
function Expect-CodecStatus([string]$prefix) {
    $rows=@(CodecRows)
    Expect (@($rows | Where-Object {$_.StartsWith($prefix)}).Count -eq 1) "Codec settings did not report $prefix."
    Expect (@($rows | Where-Object {$_.StartsWith('Supported by this player')}).Count -eq 1) 'The supported version was missing from the settings.'
    if($prefix -ne 'Installed and verified'){Expect (@($rows | Where-Object {$_.StartsWith('Installed and verified')}).Count -eq 0) 'Unverified bytes were labeled installed and verified.'}
    return @($rows | Where-Object {$_.StartsWith($prefix)})[0]
}
Case 'CODEC-CANCEL-GUI' {
    $target=Join-Path $isolated 'runtime/mpv.exe'
    $before=(Get-FileHash -LiteralPath $target).Hash
    $initial=Expect-CodecStatus 'Installed and verified'
    WaitForMainFocus
    Start-Sleep -Milliseconds 2700
    $captionBefore=[FolderNavigationMenu]::CaptionMask($script:window,$process.Id)
    $at=Position
    $dlg=Open-CodecPicker
    [PlayerReviewWindows]::DialogButton($script:window,$process.Id,$dlg,2)
    Wait-CodecUi {[PlayerReviewWindows]::Dialog($script:window,$process.Id) -eq [IntPtr]::Zero} 'The codec picker did not dismiss.'
    WaitForMainFocus
    $captionAfter=[FolderNavigationMenu]::CaptionMask($script:window,$process.Id)
    Expect ($captionAfter -ne $captionBefore) 'Cancel did not show a distinct title-bar notice.'
    Start-Sleep -Milliseconds 2900
    $captionRestored=[FolderNavigationMenu]::CaptionMask($script:window,$process.Id)
    Expect ($captionRestored -ceq $captionBefore) 'The ordinary title did not return after the notice.'
    $after=Position
    $final=Expect-CodecStatus 'Installed and verified'
    $preserved=(Get-FileHash -LiteralPath $target).Hash
    Expect ($initial -ceq $final -and $before -ceq $report.runtimeSha256 -and $preserved -ceq $before -and $after -gt $at) 'Cancel changed the codec, verified status or playback.'
    [ordered]@{statusBefore=$initial;statusAfter=$final;beforeSha256=$before;afterSha256=$preserved;slider=@($at,$after);titleGlyphMasks=@($captionBefore,$captionAfter,$captionRestored)}
}
Case 'CODEC-ALTERED-START-GUI' {
    CloseReview
    $second=(New-Item -ItemType Directory -Path (Join-Path $out 'altered-start')).FullName
    $runtimeDir=(New-Item -ItemType Directory -Path (Join-Path $second 'runtime')).FullName
    $target=Join-Path $runtimeDir 'mpv.exe'
    $script:exe=Join-Path $second 'Lightweight Player.exe'
    [IO.File]::Copy($localExe,$script:exe)
    [IO.File]::WriteAllBytes($target,[Text.Encoding]::ASCII.GetBytes('Generated invalid codec identity control'))
    $invalid=(Get-FileHash -LiteralPath $target).Hash
    Expect ($invalid -cne $report.runtimeSha256) 'The starting control unexpectedly matched the approved codec.'
    $probe=Join-Path $out 'codec identity marker.mp4'
    $ref=Join-Path $out 'codec identity marker.rgb'
    $ff=$tools['ffmpeg.exe'].Name
    $pat="color=c=0x187ABA:s=320x180:r=10:d=20,drawbox=x=0:y=0:w=iw:h=ih:c=0xD73874:t=fill:enable='mod(floor(n/5),2)'"
    [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-n','-f','lavfi','-i',$pat,'-an','-c:v','libx264','-threads','2','-pix_fmt','yuv420p','-metadata','title=Generated codec identity marker',$probe))
    [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-n','-hwaccel','none','-i',$probe,'-vf',"select='eq(n,0)+eq(n,5)',format=rgb24,crop=1:1:73:43",'-frames:v','2','-fps_mode','passthrough','-f','rawvideo','-pix_fmt','rgb24',$ref))
    $rgb=[IO.File]::ReadAllBytes($ref)
    Expect ($rgb.Length -eq 6 -and [Math]::Abs([int]$rgb[0]-[int]$rgb[3]) -gt 100) 'The independent software decode lost the two color phases.'
    OpenReview $false
    Start-Sleep -Milliseconds 450
    $failure=Expect-CodecStatus 'Installed component failed verification'
    $children=@(Get-CimInstance Win32_Process -Filter ('ParentProcessId='+$process.Id) | Where-Object Name -ieq 'mpv.exe')
    Expect ($children.Count -eq 0) 'The failed component acquired a playback child.'
    [void](Open-CodecPicker)
    ChoosePath $stock
    WaitCodecNotice
    Menu 390
    Start-Sleep -Milliseconds 800
    $verified=Expect-CodecStatus 'Installed and verified'
    $installed=(Get-FileHash -LiteralPath $target).Hash
    Expect ($installed -ceq $report.runtimeSha256) 'The replacement did not have the independently approved identity.'
    WaitForMainFocus
    Key 0x4f 1
    ChoosePath $probe
    WaitForMainFocus
    Wait-CodecUi {(Position) -gt 2} 'The repaired source did not advance.' 8000
    $children=@(Get-CimInstance Win32_Process -Filter ('ParentProcessId='+$process.Id) | Where-Object {$_.Name -ieq 'mpv.exe' -and $_.ExecutablePath -ieq $target})
    Expect ($children.Count -eq 1) 'The running codec was not the repaired same-session image.'
    $activeHash=(Get-FileHash -LiteralPath $children[0].ExecutablePath).Hash
    $at=Position
    $seen=[Collections.Generic.List[object]]::new()
    $last=-1
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {
        $color=[SeekPreviewWindows]::Color($script:window,$process.Id,$false)
        for ($p=0;$p -lt 2;$p++){
            $matches=$true
            for($c=0;$c -lt 3;$c++){if([Math]::Abs([Convert]::ToInt32($color.Substring($c*2,2),16)-[int]$rgb[$p*3+$c]) -gt 35){$matches=$false}}
            if($matches -and $p -ne $last){$seen.Add([ordered]@{phase=$p;rgb=$color;elapsedMs=$clock.ElapsedMilliseconds});$last=$p}
        }
        Start-Sleep -Milliseconds 45
    } while ($seen.Count -lt 3 -and $clock.Elapsed.TotalSeconds -lt 7)
    $after=Position
    Expect ($seen.Count -ge 3 -and $after -gt $at -and $activeHash -ceq $installed) 'The repaired child did not present three alternating independently decoded picture phases.'
    [ordered]@{startupStatus=$failure;alteredSha256=$invalid;verifiedAfterRecheck=$verified;installedSha256=$installed;activeChildSha256=$activeHash;probeSha256=(Get-FileHash $probe).Hash;referenceRgb=@($rgb);visiblePhases=$seen;slider=@($at,$after);launcherSha256=(Get-FileHash $script:exe).Hash}
}
