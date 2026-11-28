#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$Log,
    [Parameter(Mandatory)][ValidateSet('no','qsv-copy')][string]$Mode,
    [Parameter(Mandatory)][double]$BeginSeconds,
    [Parameter(Mandatory)][double]$EndSeconds,
    [Parameter(Mandatory)][ValidateRange(300,600)][int]$WindowSeconds,
    [string]$ExpectedQuality
)
$ErrorActionPreference='Stop'
if([double]::IsNaN($BeginSeconds) -or [double]::IsNaN($EndSeconds) -or
   [double]::IsInfinity($EndSeconds) -or $BeginSeconds -lt 0 -or $EndSeconds-$BeginSeconds -lt $WindowSeconds){
    throw 'Invalid playback observation window.'
}
$colorFields=@('video-out-params/pixelformat','video-out-params/colormatrix','video-out-params/primaries','video-out-params/gamma','video-out-params/colorlevels')
$numericFields=@('time-pos','estimated-frame-number','frame-drop-count','decoder-frame-drop-count','osd-width','osd-height')
$count=0
$timeChanged=$false
$frameChanged=$false
$previousStamp=$BeginSeconds
$quality=$ExpectedQuality

# Keep just the preceding observation and the output signature. mpv debug chatter can dwarf the observer records.
$reader=[IO.File]::OpenText($Log)
try{
    while($null -ne ($line=$reader.ReadLine())){
        if($line.IndexOf('[i][mpv_power_observe] POWER_', [StringComparison]::Ordinal) -lt 0){continue}
        if($line -cnotmatch '^\[\s*(\d+(?:\.\d+)?)\]\[i\]\[mpv_power_observe\] POWER_(FRAME|MODE)\b(.*)$'){continue}
        $stamp=[double]$Matches[1]
        $eventType=$Matches[2]
        if($stamp -gt $EndSeconds){continue}
        if($eventType -ceq 'FRAME' -and $stamp -lt $BeginSeconds){continue}
        if(!$Matches[3].StartsWith(' ')){throw 'Malformed observer record.'}
        $payload=$Matches[3].Trim()
        if($eventType -ceq 'MODE'){
            if($payload -cne $Mode){throw 'Conflicting active mode before the end of the playback window.'}
            continue
        }
        if($stamp -lt $previousStamp -or $stamp-$previousStamp -gt 8){throw 'Gap or reversed timestamp in playback observations.'}
        if(!$payload.StartsWith('{')){throw 'Missing observer frame JSON.'}
        $frame=$payload|ConvertFrom-Json
        foreach($key in $numericFields){
            $value=$frame.$key
            if(($value -isnot [int] -and $value -isnot [long] -and $value -isnot [double] -and $value -isnot [decimal]) -or
                [double]::IsNaN($value) -or [double]::IsInfinity($value)){throw "Missing or invalid numeric playback observation: $key"}
        }
        if($frame.'estimated-frame-number' -lt 0){throw 'Invalid estimated frame number.'}
        if($frame.'hwdec-current' -cne $Mode -or $frame.'current-vo' -cne 'gpu-next'){throw 'Decoder mode or video output mismatch.'}
        if($frame.pause -isnot [bool] -or $frame.'window-minimized' -isnot [bool] -or $frame.pause -or $frame.'window-minimized'){
            throw 'Playback pause or window visibility could not be verified.'
        }
        if($frame.'frame-drop-count' -ne 0 -or $frame.'decoder-frame-drop-count' -ne 0){throw 'Nonzero dropped-frame counter.'}
        if($frame.'osd-width' -le 0 -or $frame.'osd-height' -le 0){throw 'Missing output geometry.'}
        foreach($key in $colorFields){
            $value=$frame.$key
            if($value -isnot [string] -or [string]::IsNullOrWhiteSpace($value) -or $value -in 'unknown','unavailable','auto'){
                throw "Missing output format or color observation: $key"
            }
        }
        $signature=@($frame.'video-out-params/pixelformat',$frame.'video-out-params/colormatrix',$frame.'video-out-params/primaries',
            $frame.'video-out-params/gamma',$frame.'video-out-params/colorlevels',$frame.'osd-width',$frame.'osd-height') -join '/'
        if($quality -and $quality -cne $signature){throw 'Output format, geometry or color description differs.'}
        $quality=$signature
        if($count){
            if($frame.'time-pos' -ne $previousTime){$timeChanged=$true}
            elseif($stamp-$previousStamp -ge 2){throw 'Player time did not progress.'}
            if($frame.'estimated-frame-number' -ne $previousFrame){$frameChanged=$true}
        }
        $previousTime=$frame.'time-pos'
        $previousFrame=$frame.'estimated-frame-number'
        $previousStamp=$stamp
        $count++
    }
}finally{$reader.Dispose()}
if($count -lt $WindowSeconds/5 -or $EndSeconds-$previousStamp -gt 8){throw 'Insufficient playback coverage across the measurement window.'}
if(!$timeChanged -or !$frameChanged){throw 'Playback time and estimated frame number must both progress.'}
[pscustomobject]@{quality=$quality;activeSamples=$count}
