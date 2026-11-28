#requires -Version 5.1
param([Parameter(Mandatory)][string]$ClipPath,[Parameter(Mandatory)][string]$SourceSha256,
    [Parameter(Mandatory)][string]$MpvPath,[Parameter(Mandatory)][string]$AdapterName,
    [Parameter(Mandatory)][string]$PrivateDirectory,[ValidateSet(1,3)][int]$Blocks=3,
    [ValidateRange(300,600)][int]$WindowSeconds=300,[ValidateRange(0,2)][int]$InputRetries=0,
    [ValidateRange(0,2)][int]$BackgroundRetries=0,[ValidateRange(1,9)][int]$FirstSlot=1,[switch]$PreflightOnly)
$ErrorActionPreference='Stop'
if($FirstSlot -gt 3*$Blocks){throw 'FirstSlot is outside the selected measurement plan.'}
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
Add-Type -AssemblyName System.Windows.Forms
if(!('Phase0Meter' -as [type])){
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Phase0Meter {
    [StructLayout(LayoutKind.Sequential)] public struct Power {public byte ac, flags, percent, saver;public int life, full;}
    [StructLayout(LayoutKind.Sequential)] struct LastInput {public uint size, time;}
    [DllImport("kernel32.dll")] static extern bool GetSystemPowerStatus(out Power p);
    [DllImport("kernel32.dll")] static extern bool GetSystemTimes(out long idle,out long kernel,out long user);
    [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref LastInput input);
    [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags);
    public static Power PowerState(){Power p;if(!GetSystemPowerStatus(out p))throw new Exception("Power state unavailable");return p;}
    public static long[] Cpu(){long i,k,u;if(!GetSystemTimes(out i,out k,out u))throw new Exception("CPU state unavailable");return new long[]{i,k+u};}
    public static uint InputTick(){LastInput x=new LastInput();x.size=8;if(!GetLastInputInfo(ref x))throw new Exception("Input state unavailable");return x.time;}
}
'@
}
if(!('Phase0PowerScheme' -as [type])){
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class Phase0PowerScheme {
    [DllImport("powrprof.dll", ExactSpelling=true)] static extern uint PowerGetActiveScheme(IntPtr root, out IntPtr scheme);
    [DllImport("kernel32.dll", ExactSpelling=true, SetLastError=true)] static extern IntPtr LocalFree(IntPtr memory);
    public static Guid Read(){
        IntPtr scheme;
        uint status=PowerGetActiveScheme(IntPtr.Zero,out scheme);
        if(status!=0)throw new Win32Exception((int)status);
        if(scheme==IntPtr.Zero)throw new InvalidOperationException("Active power scheme unavailable.");
        try{
            Guid id=(Guid)Marshal.PtrToStructure(scheme,typeof(Guid));
            if(id==Guid.Empty)throw new InvalidOperationException("Empty active power scheme.");
            return id;
        }finally{
            if(LocalFree(scheme)!=IntPtr.Zero)throw new Win32Exception(Marshal.GetLastWin32Error());
        }
    }
}
'@
}
$aggregate=[Windows.Devices.Power.Battery,Windows.Devices.Power,ContentType=WindowsRuntime]::AggregateBattery
function Read-Pack {
    $pack=@(Get-CimInstance -Namespace root/wmi -Query 'SELECT Active,Capabilities,Tag,DesignedCapacity,Granularity0,Granularity1,Granularity2,Granularity3 FROM BatteryStaticData' |Where-Object Active)
    if($pack.Count -ne 1 -or (([long]$pack[0].Capabilities -band 0x40000000) -ne 0) -or (([long]$pack[0].Capabilities -band 2147483648) -eq 0)){throw 'Expected one absolute-capacity system battery.'}
    $pack[0]
}
function Read-Display {
    $b=@(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness -Property Active,CurrentBrightness |Where-Object Active)
    $v=@(Get-CimInstance Win32_VideoController -Property CurrentHorizontalResolution,CurrentVerticalResolution,CurrentRefreshRate |Where-Object CurrentHorizontalResolution)
    if($b.Count -ne 1 -or $v.Count -ne 1){throw 'Expected one observable internal display.'}
    if($null -eq $b[0].CurrentBrightness -or !$v[0].CurrentVerticalResolution -or !$v[0].CurrentRefreshRate){throw 'Display brightness, geometry or refresh unavailable.'}
    [ordered]@{brightness=$b[0].CurrentBrightness;width=$v[0].CurrentHorizontalResolution;height=$v[0].CurrentVerticalResolution;hz=$v[0].CurrentRefreshRate;
        schemeGuid=[Phase0PowerScheme]::Read().ToString('D')} | ConvertTo-Json -Compress
}
function Read-Meter($Player) {
    $s=[Phase0Meter]::PowerState();$r=$aggregate.GetReport();$cpu=[Phase0Meter]::Cpu()
    if($null -eq $r.RemainingCapacityInMilliwattHours -or $r.RemainingCapacityInMilliwattHours -le 0 -or
       $null -eq $r.FullChargeCapacityInMilliwattHours -or $r.FullChargeCapacityInMilliwattHours -le 0 -or $s.percent -gt 100){throw 'Absolute battery energy, pack capacity or charge percentage unavailable.'}
    [pscustomobject]@{utc=[datetime]::UtcNow.ToString('o');seconds=$timer.Elapsed.TotalSeconds;mWh=[long]$r.RemainingCapacityInMilliwattHours;
        fullMWh=$r.FullChargeCapacityInMilliwattHours;ac=[int]$s.ac;saver=[int]$s.saver;percent=[int]$s.percent;state=[string]$r.Status;lastInput=[Phase0Meter]::InputTick();
        totalCpuTicks=$cpu[1];idleCpuTicks=$cpu[0];playerCpuTicks=$(if($Player){$Player.Refresh();$Player.TotalProcessorTime.Ticks}else{0})}
}

function Stop-BatteryPlayer([Diagnostics.Process]$Player) {
    if ($Player.HasExited) { return }
    try {
        if ($Player.CloseMainWindow() -and $Player.WaitForExit(3000)) { return }
        if (!$Player.HasExited) { $Player.Kill() }
    } catch [InvalidOperationException], [ComponentModel.Win32Exception] {
        if (!$Player.WaitForExit(1000)) { throw }
    }
    if (!$Player.WaitForExit(3000)) { throw 'The benchmark player did not exit after termination.' }
}

$src=Get-Phase0LocalItem $ClipPath;$image=Get-Phase0LocalItem $MpvPath
$pin=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'stock-mpv-lock.json'))|ConvertFrom-Json
$timer=[Diagnostics.Stopwatch]::StartNew()
$dir=New-Phase0Run $PrivateDirectory 'battery'
$files=@()
try{
    foreach($item in @($src,$image)){
        $files+=@($item.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read))
    }
    if((Get-FileHash -InputStream $files[0]).Hash -ne $SourceSha256 -or (Get-FileHash -InputStream $files[1]).Hash -ne $pin.exeSha256){throw 'Media or player digest mismatch.'}
    $pack=Read-Pack;$display=Read-Display;$first=Read-Meter $null
    $planDisplay=$display|ConvertFrom-Json
    # Keep the original localized scheme description in plan.json and verify it once before warm-up.
    $schemeDescription=((& "$env:SystemRoot\System32\powercfg.exe" /getactivescheme | Out-String).Trim())
    $guidPattern='(?i)\b[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}\b'
    if($LASTEXITCODE -ne 0 -or [regex]::Match($schemeDescription,$guidPattern).Value -ne $planDisplay.schemeGuid){
        throw 'Active power scheme description and observed GUID could not be matched.'
    }
    $planDisplay | Add-Member -NotePropertyName scheme -NotePropertyValue $schemeDescription
    $order=@('idle','no','qsv-copy','qsv-copy','idle','no','no','qsv-copy','idle')
    $observer=Join-Path $PSScriptRoot 'mpv-power-observe.lua'
    $validator=Join-Path $PSScriptRoot 'Read-BatteryPlayback.ps1'
    $plan=[ordered]@{private=$true;sourceSha256=$SourceSha256;mpvSha256=$pin.exeSha256;observerSha256=(Get-FileHash $observer).Hash;runnerSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;adapter=$AdapterName;
        playbackValidatorSha256=(Get-FileHash -LiteralPath $validator).Hash;
        meter='Windows aggregate BatteryReport.RemainingCapacityInMilliwattHours';static=$pack|Select-Object Capabilities,Tag,DesignedCapacity,Granularity0,Granularity1,Granularity2,Granularity3;
        initial=$first;display=$planDisplay;order=@($order|Select-Object -First (3*$Blocks));firstSlot=$FirstSlot;windowSeconds=$WindowSeconds;warmupSeconds=120;cadenceSeconds=10;maxInputRetries=$InputRetries;maxBackgroundRetries=$BackgroundRetries;
        scenario='Single local input on continuous file loop. GPU-next D3D11, 960x540, audio and subtitles disabled, idle at the same desktop. Loop transitions included.';
        bounds='Reject AC, non-discharge, saver/display/scheme/pack changes, input during measurement, capacity rise, sampling gap >25s, two consecutive non-player CPU windows >20%, missing playback evidence or reported drops.'}
    Write-Phase0Json (Join-Path $dir 'plan.json') $plan
    if($PreflightOnly){Join-Path $dir 'plan.json';return}
    if($first.ac -ne 0 -or $first.state -ne 'Discharging'){throw 'Unplugged, discharging battery required.'}
    if(![Phase0Meter]::SetThreadExecutionState([uint32]2147483651)){throw 'Could not keep the display and PC awake.'}
    try{
        $usedInputRetries=0;$usedBackgroundRetries=0;$attempt=0;$quality=$null
        for($index=$FirstSlot-1;$index -lt 3*$Blocks;$index++){
            $mode=$order[$index];$slot=('trial-{0:D2}-{1}' -f ($index+1),$mode);$player=$null
            $stem=if($attempt){"$slot-retry$attempt"}else{$slot}
            $log=Join-Path $dir ($stem+'.log');$trace=Join-Path $dir ($stem+'.jsonl')
            $journal=[IO.StreamWriter]::new($trace,$false,[Text.UTF8Encoding]::new($false));$journal.AutoFlush=$true
            $trial=[ordered]@{mode=$mode;block=1+[int][math]::Floor($index/3);attempt=1+$attempt;status='FAIL';trace=$trace;playbackLog=$null}
            $retryCause=$null
            try{
                if($mode -ne 'idle'){
                    $argv=@('--player-operation-mode=cplayer','--no-config','--idle=no','--loop-file=inf','--no-terminal','--load-scripts=no','--ytdl=no','--audio=no','--sub=no','--sub-auto=no','--osc=no','--osd-level=0','--geometry=960x540+100+100','--title=Phase 0 battery measurement','--vo=gpu-next','--gpu-context=d3d11','--gpu-api=d3d11',('--d3d11-adapter='+$AdapterName),('--hwdec='+$mode),'--save-position-on-quit=no',('--script='+$observer),('--log-file='+$log))
                    if($mode -ne 'no'){$argv+='--hwdec-software-fallback=no'}
                    $argv+=@('--',$src.FullName)
                    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$image.FullName;$si.WorkingDirectory=$dir;$si.UseShellExecute=$false;$si.CreateNoWindow=$true
                    $si.Arguments=(@(foreach($arg in $argv){if($arg.Contains('"') -or $arg.EndsWith('\')){throw 'Invalid player argument.'};'"'+$arg+'"'}) -join ' ')
                    $player=[Diagnostics.Process]::Start($si);$trial.playbackLog=$log;$trial.arguments=$argv
                }
                $start=$timer.Elapsed.TotalSeconds;$prev=$null;$begin=$null;$busy=0
                do{
                    if($player -and $player.HasExited){throw 'Player exited before the end of the trial.'}
                    $s=Read-Meter $player;$journal.WriteLine(($s|ConvertTo-Json -Compress))
                    if($s.ac -ne 0 -or $s.state -ne 'Discharging' -or $s.percent -lt 20 -or $s.saver -ne $first.saver -or $s.fullMWh -ne $first.fullMWh){throw 'Battery source, SOC, pack capacity or saver condition changed.'}
                    if($prev -and ($s.mWh -gt $prev.mWh -or $s.seconds-$prev.seconds -gt 25)){throw 'Discontinuous battery telemetry.'}
                    if((Read-Display) -cne $display -or (Read-Pack).Tag -ne $pack.Tag){throw 'Display, active power plan or battery changed.'}
                    if($begin){
                        if($s.lastInput -ne $begin.lastInput){
                            if($usedInputRetries -lt $InputRetries){$retryCause='input'}
                            throw 'User input during measurement.'
                        }
                        $dt=$s.totalCpuTicks-$prev.totalCpuTicks
                        if($dt -le 0){throw 'Invalid CPU time delta.'}
                        $load=1.0-(($s.idleCpuTicks-$prev.idleCpuTicks)+($s.playerCpuTicks-$prev.playerCpuTicks))/$dt
                        $busy=if($load -gt 0.2){$busy+1}else{0}
                        if($busy -ge 2){
                            if($usedBackgroundRetries -lt $BackgroundRetries){$retryCause='background'}
                            throw 'Sustained background CPU work above declared limit.'
                        }
                    }elseif($s.seconds-$start -ge 120){$begin=$s;$trial.begin=$begin}
                    $prev=$s
                    if($begin -and $s.seconds-$begin.seconds -ge $WindowSeconds){break}
                    Start-Sleep -Seconds 10
                }while($true)
                $trial.end=$s;$trial.elapsedSeconds=$s.seconds-$begin.seconds
                if($s.mWh -ge $begin.mWh){throw 'Unresolved battery energy at endpoints.'}
                if($player){
                    # mpv can deny shared reads until it closes its log. Stop after the energy endpoint.
                    Stop-BatteryPlayer $player
                    $trial.playbackWindow=[ordered]@{beginSeconds=$begin.seconds-$start;endSeconds=$s.seconds-$start}
                    $check=& $validator -Log $log -Mode $mode -BeginSeconds $trial.playbackWindow.beginSeconds -EndSeconds $trial.playbackWindow.endSeconds -WindowSeconds $WindowSeconds -ExpectedQuality $quality
                    $quality=$check.quality;$trial.quality=$quality;$trial.activeSamples=$check.activeSamples
                }
                $trial.watts=3.6*($begin.mWh-$s.mWh)/$trial.elapsedSeconds;$trial.status='PASS'
            }catch{$trial.reason=$_.Exception.Message}
            finally{
                $journal.Dispose()
                if($player){
                    try{Stop-BatteryPlayer $player}catch{$retryCause=$null;$trial.status='FAIL';$trial.reason=$_.Exception.Message}
                    finally{$player.Dispose()}
                }
                $receipt=if($retryCause){'rejected-'+$stem+'.json'}else{$slot+'.json'}
                Write-Phase0Json (Join-Path $dir $receipt) $trial
            }
            if($retryCause){
                if($retryCause -eq 'input'){$usedInputRetries++}else{$usedBackgroundRetries++}
                $attempt++;$index--;continue
            }
            if($trial.status -ne 'PASS'){throw $trial.reason}
            $attempt=0
        }
    }finally{[void][Phase0Meter]::SetThreadExecutionState([uint32]2147483648)}
    $dir
}finally{foreach($handle in $files){$handle.Dispose()}}
