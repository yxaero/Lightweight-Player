#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$build=(Get-Phase0LocalItem $BuildDirectory -Directory).FullName
$buildInfo=Join-Path $build 'build-info.json'
$buildData=Get-Content -Raw -LiteralPath $buildInfo | ConvertFrom-Json
if ($buildData.configuration -cne 'Release' -or ![object]::Equals($buildData.asan,$false) -or
    !(Select-String -LiteralPath (Join-Path $build 'CMakeCache.txt') -Pattern '^CMAKE_BUILD_TYPE:STRING=Release$' -Quiet)) {
    throw 'An ordinary Release build from Build-Phase0.ps1 is required.'
}
$out=New-Phase0Run $PrivateDirectory 'local-player-close'
$install=& (Join-Path $scripts 'Install-LocalPlayer.ps1') -BuildDirectory $build -MpvPath $MpvPath -InstallDirectory (Join-Path $out 'stage') -ProjectShortcut (Join-Path $out 'test.lnk')
$stage=Split-Path -Parent $install.Executable
$runtime=Join-Path $stage 'runtime/mpv.exe'
$helper=Join-Path $PSScriptRoot 'PlayerCloseWindows.cs'
$helperHash=(Get-FileHash -LiteralPath $helper).Hash
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes,WindowsBase
if (!('PlayerCloseWindows' -as [type])) {
    $assemblies=@([System.Windows.Automation.AutomationElement].Assembly.Location,
        [System.Windows.Automation.AutomationProperty].Assembly.Location,[System.Windows.Rect].Assembly.Location)
    Add-Type -Path $helper -ReferencedAssemblies $assemblies
    [AppDomain]::CurrentDomain.SetData('LightweightPlayer.CloseObserver.Sha256',$helperHash)
} elseif ([AppDomain]::CurrentDomain.GetData('LightweightPlayer.CloseObserver.Sha256') -cne $helperHash) {
    throw 'The loaded close observer differs from the recorded source. Run in a fresh PowerShell process.'
}
function Get-HeldChild([Diagnostics.Process]$Launcher){
    $children=@(Get-CimInstance Win32_Process -Filter ('ParentProcessId='+$Launcher.Id) | Where-Object {$_.Name -ieq 'mpv.exe'})
    if ($children.Count -ne 1 -or $children[0].ExecutablePath -ine $runtime) {return $null}
    $child=[Diagnostics.Process]::GetProcessById([int]$children[0].ProcessId)
    try {
        [void]$child.Handle
        if ([PlayerCloseWindows]::ImagePath($child.Handle) -ine $runtime -or $child.StartTime -lt $Launcher.StartTime) {throw 'Child changed before handle acquisition.'}
        return $child
    } catch {$child.Dispose();throw}
}
function Get-ThreadObservation([Diagnostics.Process]$Launcher,[Diagnostics.Process]$Child,[uint32]$UiThread){
    foreach($process in $Launcher,$Child){
        try {
            if($process.HasExited){continue}
            $process.Refresh()
            foreach($thread in $process.Threads){
                try {
                    $state=[string]$thread.ThreadState
                    $reason=if($state -ceq 'Wait'){[string]$thread.WaitReason}
                    [ordered]@{pid=$process.Id;tid=$thread.Id;ui=($thread.Id -eq $UiThread);state=$state;waitReason=$reason}
                } catch {[ordered]@{pid=$process.Id;tid=$thread.Id;error=$_.Exception.Message}}
            }
        } catch {[ordered]@{pid=$process.Id;error=$_.Exception.Message}}
    }
}
function Observe-Close($Result,$Launcher,$Child,[IntPtr]$Window,[string]$Route){
    # These are the original identities; neither a vanished HWND nor a reused PID signifies exit.
    $parentHandle=$Launcher.Handle
    $childHandle=$Child.Handle
    [uint32]$pidAtWindow=0
    $uiThread=[PlayerCloseWindows]::GetWindowThreadProcessId($Window,[ref]$pidAtWindow)
    if($pidAtWindow -ne $Launcher.Id -or ![PlayerCloseWindows]::IsOriginalWindow($Window,$Launcher.Id)){
        throw 'The close target changed before the request.'
    }
    $invoke=$null
    if ($Route -ceq 'titleButton'){
        $button=[PlayerCloseWindows]::Control($Window,113)
        if ($button -eq [IntPtr]::Zero){throw 'A unique title-bar Close player button was not found.'}
        $element=[System.Windows.Automation.AutomationElement]::FromHandle($button)
        if ($element.Current.Name -cne 'Close player' -or $element.Current.ProcessId -ne $Launcher.Id){throw 'Unexpected accessible close target.'}
        $invoke=$element.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
    }
    $o=[ordered]@{route=$Route;hwnd=$Window.ToInt64();windowClass=[PlayerCloseWindows]::ClassName($Window);uiThread=$uiThread;
        observerPID=$PID;parentPID=$Launcher.Id;childPID=$Child.Id;deadlineMs=7000;accepted=$false;requestError=$null;
        parentMs=$null;childMs=$null;windowGoneMs=$null;parentExit=$null;childExit=$null;samples=@()}
    $Result.close=$o
    $clock=[Diagnostics.Stopwatch]::StartNew()
    $dispatch=$null
    if($invoke){$dispatch=[PlayerCloseWindows]::InvokeClose($invoke)}
    else{$o.accepted=[PlayerCloseWindows]::PostClose($Window)}
    $nextSample=7000
    $repeatSnapshot=$false
    do {
        if($dispatch -and $dispatch.IsCompleted){
            $o.accepted=$dispatch.Status -eq 'RanToCompletion'
            if($dispatch.IsFaulted){$o.requestError=$dispatch.Exception.GetBaseException().Message}
        }
        if($null -eq $o.parentMs -and [PlayerCloseWindows]::Exited($parentHandle)){
            $o.parentMs=$clock.ElapsedMilliseconds
            $o.parentExit=[PlayerCloseWindows]::ExitCode($parentHandle)
        }
        if($null -eq $o.childMs -and [PlayerCloseWindows]::Exited($childHandle)){
            $o.childMs=$clock.ElapsedMilliseconds
            $o.childExit=[PlayerCloseWindows]::ExitCode($childHandle)
        }
        $windowAlive=[PlayerCloseWindows]::IsOriginalWindow($Window,$Launcher.Id)
        if (!$windowAlive -and $null -eq $o.windowGoneMs){$o.windowGoneMs=$clock.ElapsedMilliseconds}
        $done=$null -ne $o.parentMs -and $null -ne $o.childMs -and $null -ne $o.windowGoneMs
        if ($clock.ElapsedMilliseconds -ge $nextSample -and $o.samples.Count -lt 2){
            $o.samples+=@([ordered]@{elapsedMs=$clock.ElapsedMilliseconds;parentAlive=($null -eq $o.parentMs);childAlive=($null -eq $o.childMs);
                windowExists=$windowAlive;threads=@(Get-ThreadObservation $Launcher $Child $uiThread)})
            $repeatSnapshot=$o.samples.Count -eq 1 -and $null -eq $o.parentMs
            $nextSample=$clock.ElapsedMilliseconds+650
        }
        if ($done -and !$repeatSnapshot -and (!$dispatch -or $dispatch.IsCompleted)){break}
        Start-Sleep -Milliseconds 20
    } while($clock.ElapsedMilliseconds -lt 15000)
    $o.observedUntilMs=$clock.ElapsedMilliseconds
    if (!$o.accepted -or !$done -or $o.parentMs -gt 7000 -or $o.childMs -gt 7000 -or $o.windowGoneMs -gt 7000 -or
        $o.parentExit -ne 0 -or $o.childExit -ne 0){throw 'The original window or process handles did not meet the shared close criteria.'}
}

$gen=(Get-Phase0LocalItem $FixtureDirectory -Directory).FullName
$catalog=Join-Path $gen 'fixtures.json'
$manifest=Get-Content -Raw -LiteralPath $catalog | ConvertFrom-Json
$sequence='avc420-long','avc422-long','avc420-long','hevc422-long','avc420-long','avc422-long','avc420-long','hevc422-long','avc420-long','avc422-long','avc420-long','avc422-long','hevc422-long'
$fixtures=@{}
$tools=Open-Phase0Tools $BinDirectory
try {
    foreach($id in @($sequence|Select-Object -Unique)){
        $entry=@($manifest.samples|Where-Object {$_.id -ceq $id})
        $file=(Get-Phase0LocalItem (Join-Path $gen ($id+'.mp4'))).FullName
        $codec=if($id -ceq 'hevc422-long'){'hevc'}else{'h264'}
        $format=if($id -ceq 'avc420-long'){'yuv420p'}else{'yuv422p10le'}
        if($entry.Count -ne 1 -or $entry[0].source -cne 'synthetic' -or $entry[0].file -cne ($id+'.mp4') -or
            $entry[0].codec -cne $codec -or $entry[0].pixelFormat -cne $format -or (Get-FileHash -LiteralPath $file).Hash -ine $entry[0].sha256){throw "Generated fixture identity mismatch for $id."}
        $movie=Join-Path $out ($id+'-loop.mp4')
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-hide_banner','-v','error','-xerror','-n','-stream_loop','49','-protocol_whitelist','file','-f','mov','-i',$file,'-map','0:v:0','-c:v','copy','-an','-sn','-dn',$movie))
        $stream=(Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-protocol_whitelist','file','-f','mov','-select_streams','v:0','-show_entries','stream=codec_name,pix_fmt,nb_frames,duration','-of','json',$movie)|ConvertFrom-Json).streams[0]
        if ($stream.nb_frames -ne 800 -or $stream.codec_name -cne $codec -or $stream.pix_fmt -cne $format -or [double]$stream.duration -lt 25){throw "Generated remux properties differ for $id."}
        $fixtures[$id]=[ordered]@{movie=$movie;sha256=(Get-FileHash -LiteralPath $movie).Hash;sourceSha256=$entry[0].sha256;stream=$stream}
    }
} finally {foreach($handle in $tools.Values){$handle.Dispose()}}

$cases=[Collections.Generic.List[object]]::new()
for($index=0;$index -lt $sequence.Count;$index++){
    $id=$sequence[$index]
    $route=if($index -lt 10){'WM_CLOSE'}else{'titleButton'}
    $r=[ordered]@{ordinal=$index+1;fixture=$id;route=$route;status='FAIL';launcherPID=$null;childPID=$null;seekPatternUnavailablePolls=0;progress=@();close=$null;error=$null;cleanup=@()}
    $launcher=$null
    $child=$null
    try {
        $start=[Diagnostics.ProcessStartInfo]::new()
        $start.UseShellExecute=$false
        $start.FileName=$install.Executable
        $start.WorkingDirectory=$stage
        $start.Arguments='"'+$fixtures[$id].movie+'"'
        $start.EnvironmentVariables['PATH']=$env:windir+'\System32;'+$env:windir
        $launcher=[Diagnostics.Process]::Start($start)
        [void]$launcher.Handle
        $r.launcherPID=$launcher.Id
        $r.launcherImage=[PlayerCloseWindows]::ImagePath($launcher.Handle)
        if ($r.launcherImage -ine $install.Executable){throw 'Unexpected launcher image.'}
        $startup=[Diagnostics.Stopwatch]::StartNew()
        $seek=$null
        do {
            if($launcher.HasExited){throw 'Launcher exited before playback.'}
            $window=[PlayerCloseWindows]::MainWindow($launcher.Id)
            if ($window -ne [IntPtr]::Zero) {
                $handle=[PlayerCloseWindows]::Control($window,106)
                if($handle -ne [IntPtr]::Zero){
                    $slider=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
                    if($slider.Current.IsEnabled -and $slider.Current.Name -ceq 'Seek'){
                        $candidate=$null
                        if($slider.TryGetCurrentPattern([System.Windows.Automation.RangeValuePattern]::Pattern,[ref]$candidate)){
                            $seek=$candidate
                            if(!$child){$child=Get-HeldChild $launcher}
                            if($child){$r.childPID=$child.Id;break}
                        } else {
                            $r.seekPatternUnavailablePolls++
                        }
                    }
                }
            }
            Start-Sleep -Milliseconds 150
        } while($startup.ElapsedMilliseconds -lt 15000)
        if (!$child -or !$seek){throw 'Expected active playback child and seek control were unavailable.'}
        do {
            $r.progress+=@([ordered]@{elapsedMs=$startup.ElapsedMilliseconds;seekPercent=$seek.Current.Value})
            $n=$r.progress.Count
            if($n -ge 3 -and $r.progress[$n-1].seekPercent -gt $r.progress[$n-2].seekPercent -and $r.progress[$n-2].seekPercent -gt $r.progress[$n-3].seekPercent){break}
            Start-Sleep -Milliseconds 600
        } while($startup.ElapsedMilliseconds -lt 20000)
        $n=$r.progress.Count
        if($n -lt 3 -or $r.progress[$n-1].seekPercent -le $r.progress[$n-2].seekPercent -or $r.progress[$n-2].seekPercent -le $r.progress[$n-3].seekPercent){throw 'Media advancement was not observed before closing.'}
        Observe-Close $r $launcher $child $window $route
        $r.status='PASS'
    } catch {$r.error=$_.Exception.Message}
    finally {
        if($launcher -and !$child -and !$launcher.HasExited){
            try {$child=Get-HeldChild $launcher} catch {$r.cleanup+=@($_.Exception.Message)}
        }
        foreach($proc in @($launcher,$child)){
            if(!$proc){continue}
            try {
                if(!$proc.HasExited){
                    $r.cleanup+=@('Terminating held test process '+$proc.Id)
                    $proc.Kill()
                    if(!$proc.WaitForExit(3000)){$r.cleanup+=@('Still running after cleanup '+$proc.Id)}
                    $r.status='FAIL'
                }
            } catch {$r.cleanup+=@($_.Exception.Message);$r.status='FAIL'}
            finally {$proc.Dispose()}
        }
        $cases.Add($r)
        Write-Phase0Json (Join-Path $out ('case-{0:d2}.json' -f ($index+1))) $r
    }
}
$status=if(@($cases|Where-Object {$_.status -ne 'PASS'}).Count){'FAIL'}else{'PASS'}
$report=Join-Path $out 'verification.json'
Write-Phase0Json $report ([ordered]@{test='UI-LOCAL-CLOSE';status=$status;scope='Generated local playback in a private staged stock preview';criteria=@('CLOSE-01','CLOSE-02','CLOSE-03');
    launcher=$install.Executable;launcherSha256=$install.PlayerSha256;runtime=$runtime;runtimeSha256=$install.RuntimeSha256;
    osBuild=[Environment]::OSVersion.Version.ToString();powershell=$PSVersionTable.PSVersion.ToString();
    buildInfoSha256=(Get-FileHash -LiteralPath $buildInfo).Hash;mediaLockSha256=(Get-FileHash -LiteralPath (Join-Path $scripts 'phase0-media-tools.json')).Hash;
    acceptanceSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-CLOSE.md')).Hash;
    fixturesManifestSha256=(Get-FileHash -LiteralPath $catalog).Hash;fixtures=$fixtures;harnessSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;
    windowHelperSha256=$helperHash;cases=$cases})
$report
if($status -ne 'PASS'){throw 'At least one ordinary close failed. Inspect each case and its deadline or cleanup evidence.'}
