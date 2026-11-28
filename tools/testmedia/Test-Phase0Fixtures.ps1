#requires -Version 5.1
param([Parameter(Mandatory)][string]$BinDirectory, [Parameter(Mandatory)][string]$FixtureDirectory)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$dir = (Get-Phase0LocalItem $FixtureDirectory -Directory).FullName
$specFile = Join-Path $PSScriptRoot 'fixtures.json'
$spec = [IO.File]::ReadAllText($specFile) | ConvertFrom-Json
$manifestFile = Get-Phase0LocalItem (Join-Path $dir 'fixtures.json')
if ($manifestFile.Length -gt 1MB) { throw 'Fixture manifest exceeds one MiB.' }
$manifest = [IO.File]::ReadAllText($manifestFile.FullName) | ConvertFrom-Json
if ($manifest.schemaVersion -ne 1 -or $manifest.source -cne 'synthetic' -or
    $manifest.geometry.Count -ne 2 -or $manifest.geometry[0] -ne $spec.width -or $manifest.geometry[1] -ne $spec.height -or
    $manifest.rate -cne $spec.rate -or $manifest.frames -ne $spec.frames -or $manifest.specificationSha256 -ne (Get-FileHash -LiteralPath $specFile).Hash -or
    $manifest.samples.Count -ne $spec.samples.Count) { throw 'Fixture specification mismatch.' }
$tools = Open-Phase0Tools $BinDirectory
try {
    $outDir = New-Phase0Run $dir 'validation'
    $gray = Join-Path $outDir 'frame-centers.gray'
    $rows = @(foreach ($s in $spec.samples) {
        $entry = @($manifest.samples | Where-Object id -ceq $s.id)
        if ($entry.Count -ne 1 -or $entry[0].source -cne 'synthetic') { throw "Missing synthetic entry: $($s.id)" }
        if ($entry[0].codec -cne $s.codec -or $entry[0].pixelFormat -cne $s.pixelFormat -or $entry[0].gop -cne $s.gop -or
            $entry[0].file -cne ($s.id+'.mp4')) { throw "Fixture metadata mismatch: $($s.id)" }
        $clip = Get-Phase0LocalItem (Join-Path $dir ($s.id+'.mp4'))
        $hash = (Get-FileHash -LiteralPath $clip.FullName).Hash
        if ($hash -ne $entry[0].sha256) { throw "Fixture digest mismatch: $($s.id)" }
        $inputArgs = @('-protocol_whitelist','file','-f','mov','-i',$clip.FullName)
        $listing = Invoke-Phase0Tool $tools['ffprobe.exe'].Name (@('-v','error','-select_streams','v:0','-read_intervals','%+#17','-show_entries',
            'stream=codec_name,pix_fmt,width,height,avg_frame_rate:frame=pict_type','-of','json')+$inputArgs) | ConvertFrom-Json
        $v = $listing.streams[0]
        if ($v.codec_name -cne $s.codec -or $v.pix_fmt -cne $s.pixelFormat -or $v.width -ne $spec.width -or $v.height -ne $spec.height -or
            $v.avg_frame_rate -cne $spec.rate -or $listing.frames.Count -ne $spec.frames) { throw "Encoded stream mismatch: $($s.id)" }
        $types = @($listing.frames | ForEach-Object pict_type)
        $inter = @($types | Where-Object { $_ -in 'P','B' }).Count
        if (($s.gop -eq 'intra' -and @($types | Where-Object { $_ -ne 'I' }).Count) -or ($s.gop -eq 'inter' -and !$inter)) {
            throw "GOP mismatch: $($s.id)"
        }
        $argsForDecode = @('-nostdin','-v','error','-xerror','-hwaccel','none','-threads','1')+$inputArgs+
            @('-map','0:v:0','-an','-fps_mode','passthrough','-frames:v',[string]($spec.frames+1),'-pix_fmt','gray','-f','rawvideo',$gray)
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $argsForDecode)
        $plane = $spec.width * $spec.height
        if ((Get-Item -LiteralPath $gray).Length -ne $spec.frames*$plane) { throw "Decoded length mismatch: $($s.id)" }
        $pixels = [IO.File]::ReadAllBytes($gray)
        for ($n=0; $n -lt $spec.frames; $n++) {
            $start = $n*$plane + 8*$spec.width + 8
            $code=0
            for ($bit=23; $bit -ge 0; $bit--) {
                $code = 2*$code + [int]($pixels[$start + $bit*16] -gt 127)
            }
            $index=$code -band 0xfffff
            $fold=$index -bxor ($index -shr 4) -bxor ($index -shr 8) -bxor ($index -shr 12) -bxor ($index -shr 16)
            if ($index -ne $n -or ($fold -band 15) -ne ($code -shr 20)) { throw "Frame code mismatch: $($s.id) frame $n" }
        }
        [IO.File]::Delete($gray)
        [ordered]@{id=$s.id; sha256=$hash; validatedFrames=$spec.frames; pictureTypes=($types -join ''); status='PASS'}
    })
    $report = Join-Path $outDir 'validation.json'
    Write-Phase0Json $report ([ordered]@{schemaVersion=1; layer='L2 software decode'; status='PASS'; samples=$rows;
        verifierSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash; ffprobeSha256=(Get-FileHash -LiteralPath $tools['ffprobe.exe'].Name).Hash})
    $report
} finally {
    if ($gray -and [IO.File]::Exists($gray)) { [IO.File]::Delete($gray) }
    foreach ($h in $tools.Values) { $h.Dispose() }
}
