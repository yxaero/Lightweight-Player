#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$ClipPath,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [Parameter(Mandatory)][string]$FfprobePath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$FfprobeSha256,
    [switch]$Synthetic
)

$ErrorActionPreference = 'Stop'
$repo = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
$template = [IO.File]::ReadAllText((Join-Path $repo 'templates/PRIVATE_SAMPLE_MANIFEST.json'))
$utf8 = New-Object Text.UTF8Encoding($false)

function Get-LocalItem([string]$Path, [bool]$Directory) {
    $absolute = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    if ($absolute -notmatch '^[A-Za-z]:\\[^:]*$' -or
        (New-Object IO.DriveInfo($absolute.Substring(0, 1))).DriveType -eq 'Network') {
        throw 'Choose a local filesystem path.'
    }
    $item = Get-Item -LiteralPath $absolute -Force
    if ($item.PSIsContainer -ne $Directory) { throw "Unexpected file or directory type: $Path" }
    $ancestor = $item
    while ($null -ne $ancestor) {
        if ($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Choose a path without links or junctions: $Path"
        }
        if ($Directory -and (Test-Path -LiteralPath (Join-Path $ancestor.FullName 'scripts/Collect-Hw000.ps1'))) {
            throw 'Choose a private output directory outside the project.'
        }
        if ($ancestor -is [IO.FileInfo]) { $ancestor = $ancestor.Directory }
        else { $ancestor = $ancestor.Parent }
    }
    return $item
}

function Get-ProbeValue($Value) {
    if ($null -ne $Value -and "$Value" -notin @('', 'N/A', 'unknown', '0/0')) { return $Value }
}

function Invoke-ClipProbe([string]$InputFile, [string]$OutputFile) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $probe.FullName
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.WorkingDirectory = $stage
    $start.EnvironmentVariables.Remove('FFREPORT')
    # Only selected scalar fields can reach the private report. Keep every stream and its index.
    $entries = 'program_version:format=format_name,duration,bit_rate:stream=index,codec_type,codec_name,profile,level,pix_fmt,bits_per_raw_sample,width,height,field_order,avg_frame_rate,r_frame_rate,time_base,bit_rate,duration,color_range,color_space,color_transfer,color_primaries,chroma_location,channels,sample_rate:stream_disposition=attached_pic'
    # Double quotes cannot occur in a Windows filename. Both file arguments are absolute leaf paths.
    $start.Arguments = '-v quiet -protocol_whitelist file -format_whitelist mov,matroska,webm,mxf,mpegts,mpeg,avi,h264,hevc,ivf -max_streams 128 -probesize 10000000 -analyzeduration 10000000 -of json -show_entries ' +
        $entries + ' -o "' + $OutputFile + '" -i "' + $InputFile + '"'
    $child = [Diagnostics.Process]::Start($start)
    try {
        if (!$child.WaitForExit(60000)) { throw 'ffprobe exceeded the 60-second clip limit.' }
        if ($child.ExitCode -ne 0) { throw "ffprobe failed (exit $($child.ExitCode))." }
    } finally {
        if (!$child.HasExited) { $child.Kill(); $child.WaitForExit() }
        $child.Dispose()
    }
    $length = (Get-Item -LiteralPath $OutputFile).Length
    if ($length -eq 0 -or $length -gt 4MB) { throw 'Empty or oversized ffprobe report.' }
    return ([IO.File]::ReadAllText($OutputFile) | ConvertFrom-Json)
}

function Set-VideoFields($Sample, $Video) {
    $Sample | Add-Member NoteProperty videoStreamIndex $Video.index
    $fields = @{
        codec = 'codec_name'; profile = 'profile'; pixelFormat = 'pix_fmt'; width = 'width'; height = 'height'
        fieldOrder = 'field_order'; frameRate = 'avg_frame_rate'; timeBase = 'time_base'
        bitrate = 'bit_rate'; duration = 'duration'
    }
    foreach ($field in $fields.Keys) { $Sample.$field = Get-ProbeValue $Video.($fields[$field]) }
    if ($null -ne $Video.level -and $Video.level -ge 0) { $Sample.level = $Video.level }
    $Sample.color.range = Get-ProbeValue $Video.color_range
    $Sample.color.matrix = Get-ProbeValue $Video.color_space
    $Sample.color.transfer = Get-ProbeValue $Video.color_transfer
    $Sample.color.primaries = Get-ProbeValue $Video.color_primaries
    $Sample.color.chromaLocation = Get-ProbeValue $Video.chroma_location
    $depth = 0
    if ([int]::TryParse([string]$Video.bits_per_raw_sample, [ref]$depth) -and $depth -gt 0) {
        $Sample.bitDepth = $depth
    }
    if ($Sample.pixelFormat -match '^yuvj?(420|422|444)p(?:(9|10|12|14|16)(?:be|le))?$') {
        $Sample.chroma = @{ '420' = '4:2:0'; '422' = '4:2:2'; '444' = '4:4:4' }[$Matches[1]]
        $pixelDepth = if ($Matches[2]) { [int]$Matches[2] } else { 8 }
        if ($null -ne $Sample.bitDepth -and $Sample.bitDepth -ne $pixelDepth) {
            $Sample.bitDepth = $null
            $Sample.notes = 'Conflicting pixel format and reported sample depth. Review the bitstream.'
        } else { $Sample.bitDepth = $pixelDepth }
    }
}

$destination = Get-LocalItem $PrivateDirectory $true
$probe = Get-LocalItem $FfprobePath $false
if ($probe.Extension -ine '.exe') { throw 'Supply the pinned ffprobe Windows executable.' }
$clips = @(foreach ($path in $ClipPath) { Get-LocalItem $path $false })
if (!$clips.Count) { throw 'Select at least one clip.' }
$run = [guid]::NewGuid().ToString('N')
$stage = Join-Path $destination.FullName ('.hw000-' + $run)
$final = Join-Path $destination.FullName ('hw000-' + $run)
$createdFiles = New-Object 'Collections.Generic.List[string]'
$samples = New-Object 'Collections.Generic.List[object]'
$manifest = $template | ConvertFrom-Json

# Hold a read lock from verification through execution so the selected binary cannot be replaced.
$toolLock = $probe.Open([IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
try {
    $toolHash = (Get-FileHash -Algorithm SHA256 -InputStream $toolLock).Hash
    if ($toolHash -ne $FfprobeSha256) { throw 'ffprobe SHA-256 differs from the supplied pin.' }
    [void](New-Item -ItemType Directory -Path $stage)
    try {
        foreach ($clip in $clips) {
            $sample = ($template | ConvertFrom-Json).samples[0]
            $sample.id = 'sample-{0:D3}' -f ($samples.Count + 1)
            if ($Synthetic) { $sample.source = 'synthetic' }
            $sample.localPath = $clip.FullName
            $rawName = $sample.id + '.ffprobe.json'
            $rawPath = Join-Path $stage $rawName
            $createdFiles.Add($rawPath)
            $inputLock = $clip.Open([IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
            try {
                $sample.sha256 = (Get-FileHash -Algorithm SHA256 -InputStream $inputLock).Hash
                $report = Invoke-ClipProbe $clip.FullName $rawPath
                $video = @($report.streams | Where-Object { $_.codec_type -eq 'video' -and !$_.disposition.attached_pic })
                if (!$video.Count) { throw 'No video stream found.' }
                if ($video.Count -eq 1) { Set-VideoFields $sample $video[0] }
                else { $sample.notes = 'Multiple video streams. Select the intended index from the private ffprobe report.' }
                $sample.ffprobeLocalReport = Join-Path $final $rawName
                $samples.Add($sample)
            } catch {
                throw "$($sample.id) ($($clip.FullName)): $($_.Exception.Message)"
            } finally { $inputLock.Dispose() }
        }
        $manifest.samples = $samples.ToArray()
        $manifest | Add-Member NoteProperty ffprobeSha256 $toolHash
        $manifestPath = Join-Path $stage 'private-manifest.json'
        $createdFiles.Add($manifestPath)
        [IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 8), $utf8)
        [IO.Directory]::Move($stage, $final)
    } finally {
        if ([IO.Directory]::Exists($stage)) {
            foreach ($file in $createdFiles) { [IO.File]::Delete($file) }
            [IO.Directory]::Delete($stage)
        }
    }
} finally { $toolLock.Dispose() }

Join-Path $final 'private-manifest.json'
