#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$Probe,
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run = New-Phase0Run $PrivateDirectory 'thumbnail-decoder'
$tools = Open-Phase0Tools $BinDirectory
try {
    $stock = (Get-Phase0LocalItem $MpvPath).FullName
    $lock = Get-Content (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') -Raw | ConvertFrom-Json
    if ((Get-FileHash -LiteralPath $stock).Hash -ne $lock.exeSha256) { throw 'Runtime hash mismatch.' }
    $runtime = [IO.Directory]::CreateDirectory((Join-Path $run 'runtime')).FullName
    [IO.File]::Copy($stock,(Join-Path $runtime 'mpv.exe'))
    $test = Join-Path $run 'test_player_thumbnail_decoder.exe'
    [IO.File]::Copy((Get-Phase0LocalItem $Probe).FullName,$test)
    $sdr = Join-Path $run 'generated-sdr.mkv'
    $hdr = Join-Path $run 'generated-pq.mkv'
    $untagged = Join-Path $run 'untagged.mkv'
    $ffmpeg = $tools['ffmpeg.exe'].Name
    $common = @('-nostdin','-v','error','-n')
    $encode = @('-c:v','libx264','-preset','ultrafast','-threads','1','-pix_fmt','yuv420p')
    $inputs = @('-f','lavfi','-i','color=red:s=320x180:r=10:d=2','-f','lavfi','-i','color=blue:s=320x180:r=10:d=2','-f','lavfi','-i','color=lime:s=320x180:r=10:d=4')
    $argsSdr = $common + $inputs + @('-filter_complex','[0:v][1:v]concat=n=2:v=1:a=0[first]','-map','[first]','-map','2:v') + $encode + @('-x264-params','colorprim=bt709:transfer=bt709:colormatrix=bt709','-color_range','tv','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709',$sdr)
    [void](Invoke-Phase0Tool $ffmpeg $argsSdr)
    $argsHdr = $common + @('-f','lavfi','-i','color=red:s=320x180:r=10:d=2') + $encode + @('-x264-params','colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc','-colorspace','bt2020nc','-color_primaries','bt2020','-color_trc','smpte2084',$hdr)
    [void](Invoke-Phase0Tool $ffmpeg $argsHdr)
    [void](Invoke-Phase0Tool $ffmpeg ($common + @('-f','lavfi','-i','color=red:s=320x180:r=10:d=2') + $encode + @($untagged)))
    $before = @(Get-FileHash -LiteralPath $sdr,$hdr,$untagged | ForEach-Object Hash)
    $log = @(& $test $sdr $hdr $untagged)
    $code = $LASTEXITCODE
    $after = @(Get-FileHash -LiteralPath $sdr,$hdr,$untagged | ForEach-Object Hash)
    $record = [ordered]@{os=[Environment]::OSVersion.Version.ToString(); probeSha256=(Get-FileHash -LiteralPath $test).Hash; runtimeSha256=$lock.exeSha256; generated=$before; unchanged=(($before -join '/') -eq ($after -join '/')); observations=$log; exitCode=$code}
    Write-Phase0Json (Join-Path $run 'result.json') $record
    $log
    $run
    if ($code -ne 0 -or !$record.unchanged) { throw 'Generated decoder checks failed.' }
} finally { foreach ($h in $tools.Values) { $h.Dispose() } }
