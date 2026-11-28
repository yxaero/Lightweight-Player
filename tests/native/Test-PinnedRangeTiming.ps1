#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
$scripts = Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$run = New-Phase0Run $PrivateDirectory 'range-native-timing'
$tools = Open-Phase0Tools $BinDirectory
$runtime = $null
$cases = [Collections.Generic.List[object]]::new()
$report = [ordered]@{test='pinned-video-range-seek';cases=$cases;utc=[DateTime]::UtcNow.ToString('o')}
$culture = [Globalization.CultureInfo]::InvariantCulture
try {
    $runtime = [IO.File]::Open((Get-Phase0LocalItem $MpvPath).FullName,'Open','Read','Read')
    $hash = (Get-FileHash -InputStream $runtime).Hash
    $lock = Get-Content -LiteralPath (Join-Path $scripts 'stock-mpv-lock.json') -Raw | ConvertFrom-Json
    if ($hash -ne $lock.exeSha256) {throw 'Unexpected runtime build.'}
    $report.runtimeSha256 = $hash
    # This private observer reads the high-precision native property in the test process.
    # Ordinary playback disables scripts. A null-video observation does not prove visible pixels.
    $observer = Join-Path $run 'rangeobserver.lua'
    $scriptText = @'
local cycles, previous = 0, nil
mp.register_event("playback-restart", function()
    cycles = cycles + 1
    previous = nil
    if cycles == 4 then mp.commandv("quit", 0) end
end)
mp.add_periodic_timer(0.005, function()
    if cycles < 1 or cycles > 3 or mp.get_property_native("seeking") then return end
    local pts = mp.get_property_number("time-pos")
    if pts and pts ~= previous then
        mp.msg.info(string.format("RANGE_SAMPLE %d %.17g", cycles, pts))
        previous = pts
    end
end)
'@
    [IO.File]::WriteAllText($observer,$scriptText,[Text.UTF8Encoding]::new($false))
    foreach ($control in @(@('ntsc','30000/1001',1),@('fast','240',3))) {
        $file = Join-Path $run ($control[0]+'.mp4')
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-f','lavfi','-i',('testsrc2=size=160x90:rate='+$control[1]),'-frames:v','35','-c:v','libx264','-bf','2','-threads','2',$file))
        $oracle = Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_entries','stream=time_base:frame=best_effort_timestamp','-of','json',$file) | ConvertFrom-Json
        $ratio = $oracle.streams[0].time_base.Split('/')
        $unit = [double]$ratio[0] / [double]$ratio[1]
        $frame = [int]$control[2]
        $ticks = [long]$oracle.frames[$frame].best_effort_timestamp
        $time = $ticks * $unit
        $prior = [long]$oracle.frames[$frame-1].best_effort_timestamp * $unit
        $native = [Math]::Max($time,$prior + .005 + [Math]::Min(.0000005,($time-$prior)/2))
        $sample = [ordered]@{control=$control[0];sourceSha256=(Get-FileHash -LiteralPath $file).Hash;timeBase=$oracle.streams[0].time_base;frame=$frame;expectedTicks=$ticks;expectedSeconds=$time}
        foreach ($target in @(@('plain',$time),@('guarded',$native))) {
            $argsForPlayer = @('--no-config','--load-scripts=no','--ytdl=no','--vo=null','--ao=null','--frames=1','--terminal=yes','--input-terminal=no','--term-playing-msg=RANGE_SEEK_TIME-${=time-pos}',('--start='+$target[1].ToString('R',$culture)),$file)
            $log = Invoke-Phase0Tool $runtime.Name $argsForPlayer 15000
            $observed = [regex]::Match($log,'RANGE_SEEK_TIME-([0-9]+\.[0-9]+)')
            if (!$observed.Success) {throw 'No settled startup timestamp was reported.'}
            $sample[$target[0]] = [double]::Parse($observed.Groups[1].Value,$culture)
        }
        $sample.nativeTargetSeconds = $native
        if ([Math]::Abs($sample.guarded-$time) -gt .00000051) {throw 'Guarded seek picked a different frame.'}
        if ($control[0] -eq 'fast' -and [Math]::Abs($sample.plain-$prior) -gt .00000051) {throw 'The high-rate negative control did not distinguish the previous frame.'}
        $outFrame = $frame + 3
        $outSeconds = [long]$oracle.frames[$outFrame].best_effort_timestamp * $unit
        $nativeEnd = $outSeconds - .0000005
        $loopArgs = @('--no-config','--load-scripts=no',('--script='+$observer),'--ytdl=no','--vo=null','--ao=null','--audio=no','--speed=0.05','--terminal=yes','--input-terminal=no','--ab-loop-count=3',('--ab-loop-a='+$native.ToString('R',$culture)),('--ab-loop-b='+$nativeEnd.ToString('R',$culture)),('--start='+$native.ToString('R',$culture)),$file)
        $runLog = Invoke-Phase0Tool $runtime.Name $loopArgs 15000
        $positions = [regex]::Matches($runLog,'RANGE_SAMPLE (\d) ([.0-9eE+-]+)')
        $cycles = [Collections.Generic.List[object]]::new()
        $expectedTicks = @($frame..($outFrame-1) | ForEach-Object { [long]$oracle.frames[$_].best_effort_timestamp })
        foreach ($round in 1..3) {
            $seen = @($positions | Where-Object { [int]$_.Groups[1].Value -eq $round } | ForEach-Object {
                [long][Math]::Round([double]::Parse($_.Groups[2].Value,$culture) / $unit)
            })
            $cycles.Add($seen)
            if (($seen -join ',') -cne ($expectedTicks -join ',')) {throw "Native loop returned other ticks in round $round of $($control[0]): $($seen -join ',')."}
        }
        $sample.loopObservedTicks = $cycles
        $sample.loopExpectedTicks = $expectedTicks
        $cases.Add($sample)
    }
    $report.status = 'PASS'
} finally {
    foreach ($tool in $tools.Values) {$tool.Dispose()}
    if ($runtime) {$runtime.Dispose()}
    if (!$report.status) {$report.status='FAIL'}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
