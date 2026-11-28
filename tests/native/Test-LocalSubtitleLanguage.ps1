#requires -Version 5.1
# Draft LOCAL-SUBTITLE-LANGUAGE checks SL-01..SL-04 on generated media in an unlocked interactive session.
# Executable is a local-settings observer from New-LocalSettingsObserver.ps1. The preferred language is a
# per-user registry value shared with the normal player; the previous value is restored afterwards.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run = New-Phase0Run $PrivateDirectory 'subtitle-language'
$tools = Open-Phase0Tools $BinDirectory
$exe = (Get-Phase0LocalItem $Executable).FullName
$ffmpeg = Join-Path (Get-Phase0LocalItem $BinDirectory -Directory).FullName 'ffmpeg.exe'

# Minimal HDMV PGS stream: one opaque white rectangle from 0.5 s to 7.5 s.
function New-PgsBox([string]$Path, [int]$X, [int]$Y, [int]$W = 300, [int]$H = 80) {
    $bytes = [Collections.Generic.List[byte]]::new()
    function U16([int]$v) { [byte](($v -shr 8) -band 0xff); [byte]($v -band 0xff) }
    function Segment([double]$t, [byte]$type, [byte[]]$payload) {
        $pts = [long][Math]::Round($t * 90000)
        $bytes.AddRange([byte[]](@(0x50, 0x47, [byte](($pts -shr 24) -band 0xff), [byte](($pts -shr 16) -band 0xff),
            [byte](($pts -shr 8) -band 0xff), [byte]($pts -band 0xff), 0, 0, 0, 0, $type) + (U16 $payload.Length)))
        $bytes.AddRange($payload)
    }
    $rle = [Collections.Generic.List[byte]]::new()
    foreach ($row in 1..$H) { $rle.AddRange([byte[]]@(0x00, [byte](0xC0 -bor ($W -shr 8)), [byte]($W -band 0xff), 0x01, 0x00, 0x00)) }
    $length = $rle.Count + 4
    $window = [byte[]](@(0x01, 0x00) + (U16 $X) + (U16 $Y) + (U16 $W) + (U16 $H))
    Segment 0.5 0x16 ([byte[]](@(U16 1280) + @(U16 720) + @(0x10) + @(U16 0) + @(0x80, 0, 0, 1) + @(U16 0) + @(0, 0) + (U16 $X) + (U16 $Y)))
    Segment 0.5 0x17 $window
    Segment 0.5 0x14 ([byte[]]@(0, 0, 1, 235, 128, 128, 255))
    Segment 0.5 0x15 ([byte[]](@(U16 0) + @(0, 0xC0, [byte](($length -shr 16) -band 0xff)) + (U16 ($length -band 0xffff)) + (U16 $W) + (U16 $H) + $rle.ToArray()))
    Segment 0.5 0x80 ([byte[]]@())
    Segment 7.5 0x16 ([byte[]](@(U16 1280) + @(U16 720) + @(0x10) + @(U16 1) + @(0, 0, 0, 0)))
    Segment 7.5 0x17 $window
    Segment 7.5 0x80 ([byte[]]@())
    [IO.File]::WriteAllBytes($Path, $bytes.ToArray())
}
try {
    $video = @('-hide_banner', '-loglevel', 'error', '-f', 'lavfi', '-i', 'color=c=0x202060:size=1280x720:rate=30:duration=8')
    New-PgsBox (Join-Path $run 'eng.sup') 80 60
    New-PgsBox (Join-Path $run 'jpn.sup') 900 60
    $embedded = Join-Path $run 'two-languages.mkv'
    Invoke-Phase0Tool $ffmpeg ($video + @('-i', (Join-Path $run 'eng.sup'), '-i', (Join-Path $run 'jpn.sup'), '-map', '0', '-map', '1',
        '-map', '2', '-c:v', 'libx264', '-preset', 'veryfast', '-pix_fmt', 'yuv420p', '-c:s', 'copy', '-metadata:s:s:0', 'language=eng',
        '-metadata:s:s:1', 'language=jpn', '-disposition:s:0', 'default', '-disposition:s:1', '0', $embedded)) 120000 | Out-Null
    $sidecarDir = New-Item -ItemType Directory -Path (Join-Path $run 'sidecar')
    $clip = Join-Path $sidecarDir.FullName 'clip.mp4'
    Invoke-Phase0Tool $ffmpeg ($video + @('-c:v', 'libx264', '-preset', 'veryfast', '-pix_fmt', 'yuv420p', $clip)) 120000 | Out-Null
    [IO.File]::WriteAllText((Join-Path $sidecarDir.FullName 'clip.srt'), "1`r`n00:00:00,500 --> 00:00:07,500`r`n{\an1}PLAINPLAINPLAIN`r`n")
    [IO.File]::WriteAllText((Join-Path $sidecarDir.FullName 'clip.ja.srt'), "1`r`n00:00:00,500 --> 00:00:07,500`r`n{\an9}JAPANESEJAPANESE`r`n")
} finally { foreach ($h in $tools.Values) { $h.Dispose() } }

Add-Type -AssemblyName System.Drawing
Add-Type -Namespace SubLang -Name Native -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool GetClientRect(System.IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool ClientToScreen(System.IntPtr h, ref POINT p);
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(System.IntPtr v);
public struct RECT { public int Left, Top, Right, Bottom; }
public struct POINT { public int X, Y; }
'@
[void][SubLang.Native]::SetProcessDpiAwarenessContext([IntPtr](-4))
# Bright sampled pixels in the top-left, top-right and bottom-left regions 4 s after the window appears.
function Measure-Regions([string]$Media) {
    $p = Start-Process -FilePath $exe -ArgumentList "`"$Media`"" -WorkingDirectory (Split-Path -Parent $exe) -PassThru
    try {
        $h = [IntPtr]::Zero; $t = [Diagnostics.Stopwatch]::StartNew()
        while ($t.ElapsedMilliseconds -lt 8000 -and $h -eq [IntPtr]::Zero) { $p.Refresh(); $h = $p.MainWindowHandle; Start-Sleep -m 20 }
        if ($h -eq [IntPtr]::Zero) { throw 'The player window did not appear.' }
        while ($t.Elapsed.TotalSeconds -lt 4) { Start-Sleep -m 20 }
        $r = New-Object SubLang.Native+RECT; [void][SubLang.Native]::GetClientRect($h, [ref]$r)
        $o = New-Object SubLang.Native+POINT; [void][SubLang.Native]::ClientToScreen($h, [ref]$o)
        $bmp = New-Object Drawing.Bitmap $r.Right, $r.Bottom; $g = [Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($o.X, $o.Y, 0, 0, $bmp.Size); $g.Dispose()
        $count = { param($x0, $y0, $x1, $y1) $n = 0
            for ($y = [int]($bmp.Height * $y0); $y -lt [int]($bmp.Height * $y1); $y += 3) {
                for ($x = [int]($bmp.Width * $x0); $x -lt [int]($bmp.Width * $x1); $x += 3) {
                    $c = $bmp.GetPixel($x, $y); if ($c.R + $c.G + $c.B -gt 600) { $n++ } } }
            $n }
        $result = [pscustomobject]@{ TopLeft = (& $count 0.02 0.05 0.35 0.3); TopRight = (& $count 0.65 0.05 0.98 0.3); BottomLeft = (& $count 0.0 0.8 0.3 0.99) }
        $bmp.Dispose(); $result
    } finally { [void]$p.CloseMainWindow(); if (-not $p.WaitForExit(8000)) { $p.Kill() } }
}
$cases = [Collections.Generic.List[object]]::new()
function Test-Case([string]$id, [string]$preference, [string]$media, [scriptblock]$expect) {
    try {
        if ($preference) { New-ItemProperty -Path $key -Name SubtitleLanguage -Value $preference -PropertyType String -Force | Out-Null }
        else { Remove-ItemProperty -Path $key -Name SubtitleLanguage -ErrorAction SilentlyContinue }
        $m = Measure-Regions $media
        $observed = "TL=$($m.TopLeft) TR=$($m.TopRight) BL=$($m.BottomLeft)"
        if (& $expect $m) { $cases.Add([ordered]@{ id = $id; status = 'PASS'; preference = $preference; observed = $observed }); Write-Host "$id PASS $observed" }
        else { $cases.Add([ordered]@{ id = $id; status = 'FAIL'; preference = $preference; observed = $observed }); Write-Host "$id FAIL $observed" }
    } catch { $cases.Add([ordered]@{ id = $id; status = 'FAIL'; reason = $_.Exception.Message }); Write-Host "$id FAIL $($_.Exception.Message)" }
}
$key = 'HKCU:\Software\LightweightPlayer\Preview'
$previous = (Get-ItemProperty -Path $key -Name SubtitleLanguage -ErrorAction SilentlyContinue).SubtitleLanguage
try {
    Test-Case 'SL-01 default' '' $embedded { param($m) $m.TopLeft -gt 500 -and $m.TopRight -lt 50 }
    Test-Case 'SL-01 preferred' 'ja' $embedded { param($m) $m.TopRight -gt 500 -and $m.TopLeft -lt 50 }
    Test-Case 'SL-02 equivalent' 'en' $embedded { param($m) $m.TopLeft -gt 500 -and $m.TopRight -lt 50 }
    Test-Case 'SL-03 language sidecar' 'ja' $clip { param($m) $m.TopRight -gt 100 -and $m.BottomLeft -lt 20 }
    Test-Case 'SL-04 exact sidecar' '' $clip { param($m) $m.BottomLeft -gt 100 -and $m.TopRight -lt 20 }
    Test-Case 'SL-04 missing language sidecar' 'en' $clip { param($m) $m.BottomLeft -gt 100 -and $m.TopRight -lt 20 }
} finally {
    if ($previous) { New-ItemProperty -Path $key -Name SubtitleLanguage -Value $previous -PropertyType String -Force | Out-Null }
    else { Remove-ItemProperty -Path $key -Name SubtitleLanguage -ErrorAction SilentlyContinue }
    $report = [ordered]@{ test = 'LOCAL-SUBTITLE-LANGUAGE (draft)'; layer = 'L2'; utc = [DateTime]::UtcNow.ToString('o')
        os = [Environment]::OSVersion.Version.ToString(); playerSha256 = (Get-FileHash -LiteralPath $exe).Hash
        runtimeSha256 = (Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash
        acceptanceSha256 = (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-SUBTITLE-LANGUAGE.md')).Hash
        cases = $cases }
    Write-Phase0Json (Join-Path $run 'report.json') $report
    Write-Host "Report: $(Join-Path $run 'report.json')"
}
if (@($cases | Where-Object { $_.status -eq 'FAIL' }).Count) { exit 1 }
