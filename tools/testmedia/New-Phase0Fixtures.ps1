#requires -Version 5.1
param([Parameter(Mandatory)][string]$BinDirectory, [Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference = 'Stop'
$common = Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1'
. $common
$specPath = Join-Path $PSScriptRoot 'fixtures.json'
$spec = [IO.File]::ReadAllText($specPath) | ConvertFrom-Json
$tools = Open-Phase0Tools $BinDirectory
try {
    $dir = New-Phase0Run $PrivateDirectory 'fixtures'
    $raw = Join-Path $dir 'pattern.yuv'
    $plane = $spec.width * $spec.height
    $frame = [byte[]]::new($plane * 3)
    # Limited-range YUV444, with alternating chroma rows beneath the 24 code blocks.
    for ($i=0; $i -lt $plane; $i++) {
        $row = [math]::Floor($i / $spec.width)
        $frame[$i] = 112
        $frame[$plane+$i] = if ($row -lt $spec.blockSize) {
            if (($i % $spec.width) -ge ($spec.width/2)) {160} else {128}
        } elseif ($row % 2) { 96 } else { 160 }
        $frame[2*$plane+$i] = 128
    }
    $stream = [IO.File]::Open($raw, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try {
        for ($n=0; $n -lt $spec.frames; $n++) {
            $checksum=0
            for ($shift=0; $shift -lt 20; $shift+=4) { $checksum = $checksum -bxor (($n -shr $shift) -band 15) }
            $code = $n -bor ($checksum -shl 20)
            for ($x=0; $x -lt $spec.width; $x++) {
                $bit = [int][math]::Floor($x/$spec.blockSize)
                $frame[$x] = if (($code -shr $bit) -band 1) { 220 } else { 32 }
            }
            for ($y=1; $y -lt $spec.blockSize; $y++) { [array]::Copy($frame,0,$frame,$y*$spec.width,$spec.width) }
            $stream.Write($frame,0,$frame.Length)
        }
    } finally { $stream.Dispose() }
    $ff = $tools['ffmpeg.exe'].Name
    $rows = @(foreach ($s in $spec.samples) {
        $name = $s.id + '.mp4'
        $out = Join-Path $dir $name
        $gop = if ($s.gop -eq 'intra') {'1'} else {'12'}
        $enc = @('-c:v',$s.encoder,'-pix_fmt',$s.pixelFormat,'-g',$gop,'-bf','2','-threads:v','1','-crf','14')
        if ($s.encoder -eq 'libx265') { $enc += @('-x265-params','pools=none:frame-threads=1:log-level=error:scenecut=0') }
        $arguments = @('-nostdin','-v','error','-f','rawvideo','-pixel_format','yuv444p','-video_size',"$($spec.width)x$($spec.height)",'-framerate',$spec.rate,'-i',$raw) +
            $enc + @('-color_range','tv','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709',
                '-bsf:v',($s.codec+'_metadata=video_full_range_flag=0:colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1'),'-movflags','+write_colr','-an',$out)
        [void](Invoke-Phase0Tool $ff $arguments)
        [ordered]@{id=$s.id; source='synthetic'; file=$name; sha256=(Get-FileHash -LiteralPath $out).Hash; encoderOptions=$enc;
            codec=$s.codec; pixelFormat=$s.pixelFormat; gop=$s.gop}
    })
    $manifest = [ordered]@{schemaVersion=1; source='synthetic'; geometry=@($spec.width,$spec.height); rate=$spec.rate; frames=$spec.frames;
        code='20 index bits LSB first, then XOR of five index nibbles LSB first, 16x16 luma blocks across top row';
        specificationSha256=(Get-FileHash -LiteralPath $specPath).Hash; generatorSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;
        commonSha256=(Get-FileHash -LiteralPath $common).Hash; ffmpegSha256=(Get-FileHash -LiteralPath $ff).Hash;
        ffmpegBuild=(Invoke-Phase0Tool $ff @('-version')).Trim(); samples=$rows}
    Write-Phase0Json (Join-Path $dir 'fixtures.json') $manifest
    $dir
} finally {
    if ($raw -and [IO.File]::Exists($raw)) { [IO.File]::Delete($raw) }
    foreach ($h in $tools.Values) { $h.Dispose() }
}
