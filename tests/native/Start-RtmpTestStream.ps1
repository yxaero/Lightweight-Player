#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BinDirectory,
    [ValidatePattern('^[a-zA-Z0-9_-]{1,64}$')][string]$Marker = 'generated'
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')

# FFmpeg's RTMP output can listen for one player. Reserve a loopback port without connecting
# to the media socket: a readiness probe that connects would consume its only client.
$portSocket = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
try {
    $portSocket.Start()
    $port = ([Net.IPEndPoint]$portSocket.LocalEndpoint).Port
} finally { $portSocket.Stop() }
$url = "rtmp://127.0.0.1:$port/live/$Marker"
$handles = Open-Phase0Tools $BinDirectory
$server = $null
try {
    $filter = 'color=c=red:size=320x180:rate=12,drawbox=x=0:y=0:w=iw:h=ih:color=blue:t=fill:enable=mod(trunc(t)\,2)'
    $psi = [Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $handles['ffmpeg.exe'].Name
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.Arguments = "-hide_banner -nostdin -loglevel quiet -re -f lavfi -i $filter -f lavfi -i anullsrc=r=48000:cl=stereo -t 120 -c:v libx264 -pix_fmt yuv420p -preset ultrafast -tune zerolatency -g 12 -c:a aac -b:a 64k -f flv -listen 1 $url"
    $server = [Diagnostics.Process]::Start($psi)
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    $net = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties()
    while ($deadline.ElapsedMilliseconds -lt 5000 -and !$server.HasExited) {
        if ($net.GetActiveTcpListeners().Where({$_.Port -eq $port -and $_.Address.Equals([Net.IPAddress]::Loopback)})) {
            return [pscustomobject]@{Process = $server; Port = $port; Url = $url}
        }
        Start-Sleep -Milliseconds 50
    }
    throw 'The generated RTMP publisher did not listen on loopback.'
} catch {
    if ($server) {
        if (!$server.HasExited) { $server.Kill() }
        $server.Dispose()
    }
    throw
} finally {
    foreach ($handle in $handles.Values) { $handle.Dispose() }
}
