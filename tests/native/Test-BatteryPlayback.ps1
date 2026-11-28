#requires -Version 5.1
param([Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference = 'Stop'
$scripts = Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$reader = Get-Phase0LocalItem (Join-Path $scripts 'Read-BatteryPlayback.ps1')
$root = New-Phase0Run $PrivateDirectory 'synthetic-playback-log-controls'
$quality = 'yuv422p10le/bt.709/bt.709/bt.1886/limited/960/540'
$trusted = '[i][mpv_power_observe]'
$begin = 120
$end = 420

# The generator owns the expected input values and sample counts. Each case changes one condition.
$cases = @(
    @{id='no'; mode='no'; pass=$true; count=101; firstWindow=$true}
    @{id='qsv-long-log'; pass=$true; count=101; noise=6000}
    @{id='loop-reset'; pass=$true; count=101; loop=$true}
    @{id='untrusted-events'; pass=$true; count=101; events=@(
        '[241.000][w][mpv_power_observe] POWER_MODE no',
        '[241.010][i][another_module] POWER_MODE no',
        '[241.020][i][mpv_power_observe] quoted POWER_MODE no',
        '[241.030][i][another_module] POWER_FRAME {bad JSON}')}
    @{id='exact-eight-second-gaps'; pass=$true; count=97; boundaryGap=$true}
    @{id='no-in-window-frames'; empty=$true}
    @{id='foreign-frame-producer'; prefix='[i][another_module]'}
    @{id='wrong-frame-severity'; prefix='[v][mpv_power_observe]'}
    @{id='embedded-frame'; prefix='[i][mpv_power_observe] quoted'}
    @{id='missing-leading-coverage'; skip=@(120,123,126)}
    @{id='missing-trailing-coverage'; skip=@(414,417,420)}
    @{id='missing-interior-coverage'; skip=@(240,243)}
    @{id='insufficient-samples'; cadence=6}
    @{id='warmup-fallback'; warmupConflict=$true}
    @{id='transient-fallback'; events=@('[241.000][i][mpv_power_observe] POWER_MODE no','[241.500][i][mpv_power_observe] POWER_MODE qsv-copy')}
    @{id='fallback-at-end'; endConflict=$true}
    @{id='wrong-frame-mode'; field='hwdec-current'; value='no'}
    @{id='wrong-output'; field='current-vo'; value='null'}
    @{id='paused'; field='pause'; value=$true}
    @{id='minimized'; field='window-minimized'; value=$true}
    @{id='frozen-frame'; freezeFrames=$true}
    @{id='frozen-time'; freezeTime=$true}
    @{id='local-time-stall'; field='time-pos'; value=147}
    @{id='missing-frame-number'; remove='estimated-frame-number'}
    @{id='null-frame-number'; field='estimated-frame-number'; value=$null}
    @{id='negative-frame-number'; field='estimated-frame-number'; value=-1}
    @{id='nonfinite-frame-number'; field='estimated-frame-number'; value='NaN'}
    @{id='numeric-frame-overflow'; overflow=$true}
    @{id='nonfinite-time'; field='time-pos'; value='Infinity'}
    @{id='malformed-observation'; malformed=$true}
    @{id='missing-drop-count'; remove='frame-drop-count'}
    @{id='null-drop-count'; field='decoder-frame-drop-count'; value=$null}
    @{id='dropped'; field='frame-drop-count'; value=1}
    @{id='negative-counter'; field='decoder-frame-drop-count'; value=-1}
    @{id='empty-dimensions'; field='osd-width'; value=0}
    @{id='missing-quality-field'; remove='video-out-params/primaries'}
    @{id='unknown-quality'; allField='video-out-params/primaries'; value='unknown'; firstWindow=$true}
    @{id='changed-quality'; field='video-out-params/colorlevels'; value='full'}
    @{id='different-matched-quality'; expectedQuality='yuv420p/bt.709/bt.709/bt.1886/limited/960/540'}
)

$results = @(foreach ($case in $cases) {
    $mode = if ($case.mode) { $case.mode } else { 'qsv-copy' }
    $log = Join-Path $root ($case.id + '.log')
    $lines = [Collections.Generic.List[string]]::new()
    for ($i = 0; $i -lt $case.noise; $i++) { $lines.Add('[01.000][v][cplayer] unrelated verbose output') }
    if ($case.warmupConflict) { $lines.Add('[02.000][i][mpv_power_observe] POWER_MODE no') }
    $lines.Add("[03.000]${trusted} POWER_MODE $mode")
    # Neither a malformed warm-up frame nor a teardown transition supplies measured-window evidence.
    $lines.Add("[119.999]${trusted} POWER_FRAME {outside window}")
    $prefix = if ($case.prefix) { $case.prefix } else { $trusted }
    $cadence = if ($case.cadence) { $case.cadence } else { 3 }
    $times = @($begin..$end | Where-Object { ($_ - $begin) % $cadence -eq 0 })
    if ($case.boundaryGap) { $times = @(128) + @(129..411 | Where-Object { $_ % 3 -eq 0 }) + @(412) }
    foreach ($t in $times) {
        if ($t -eq 243) { foreach ($event in $case.events) { $lines.Add($event) } }
        if ($case.empty -or $t -in $case.skip) { continue }
        $timePos = $t - $begin
        if ($case.loop) { $timePos = $timePos % 16 }
        $frame = [ordered]@{
            'hwdec-current'=$mode; 'current-vo'='gpu-next'; 'time-pos'=$timePos; 'estimated-frame-number'=24*$timePos
            pause=$false; 'window-minimized'=$false; 'frame-drop-count'=0; 'decoder-frame-drop-count'=0
            'osd-width'=960; 'osd-height'=540; 'video-out-params/pixelformat'='yuv422p10le'
            'video-out-params/colormatrix'='bt.709'; 'video-out-params/primaries'='bt.709'
            'video-out-params/gamma'='bt.1886'; 'video-out-params/colorlevels'='limited'
        }
        if ($case.freezeFrames) { $frame['estimated-frame-number'] = 0 }
        if ($case.freezeTime) { $frame['time-pos'] = 0 }
        if ($case.allField) { $frame[$case.allField] = $case.value }
        if ($t -eq 270) {
            if ($case.field) { $frame[$case.field] = $case.value }
            if ($case.remove) { $frame.Remove($case.remove) }
        }
        $payload = if ($case.malformed -and $t -eq 270) { '{bad JSON}' } else { ConvertTo-Json $frame -Compress }
        if ($case.overflow -and $t -eq 270) { $payload = $payload.Replace('"estimated-frame-number":3600', '"estimated-frame-number":1e999') }
        $lines.Add("[$t.000]${prefix} POWER_FRAME $payload")
    }
    if ($case.endConflict) { $lines.Add("[420.000]${trusted} POWER_MODE no") }
    $lines.Add("[420.001]${trusted} POWER_MODE post-end")
    [IO.File]::WriteAllLines($log, $lines.ToArray(), [Text.UTF8Encoding]::new($false))

    $before = (Get-FileHash -LiteralPath $log).Hash
    $expectedQuality = if ($case.expectedQuality) { $case.expectedQuality } else { $quality }
    $arguments = @{Log=$log;Mode=$mode;BeginSeconds=$begin;EndSeconds=$end;WindowSeconds=300}
    if (!$case.firstWindow) { $arguments.ExpectedQuality = $expectedQuality }
    $result = $null
    $reason = $null
    $timer = [Diagnostics.Stopwatch]::StartNew()
    try {
        $result = & $reader.FullName @arguments
    } catch {
        $reason = $_.Exception.Message
    } finally {
        $timer.Stop()
    }
    $intact = (Get-FileHash -LiteralPath $log).Hash -ceq $before
    $ok = if ($case.pass) {
        !$reason -and $result.quality -ceq $quality -and $result.activeSamples -eq $case['count']
    } else {
        $null -eq $result -and ![string]::IsNullOrWhiteSpace($reason)
    }
    [ordered]@{
        test=$case.id; status=$(if ($ok -and $intact) { 'PASS' } else { 'FAIL' })
        expectedSamples=$case['count']; activeSamples=$result.activeSamples; reason=$reason
        sourceLines=$lines.Count; inputSha256=$before; sourceUnchanged=$intact; elapsedMs=$timer.ElapsedMilliseconds
    }
})
$out = Join-Path $root 'controls.json'
Write-Phase0Json $out ([ordered]@{
    inputs='Generated mpv observer logs only. Elapsed time covers the parser invocation.'
    psVersion=$PSVersionTable.PSVersion.ToString(); readerSha256=(Get-FileHash -LiteralPath $reader.FullName).Hash
    testSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash; cases=$results
})
$out
if (@($results | Where-Object status -ne 'PASS').Count) { throw 'Battery playback evidence controls failed.' }
