#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'rtmp-control'
$build=(Get-Phase0LocalItem $BuildDirectory -Directory).FullName
$stock=(Get-Phase0LocalItem $Runtime).FullName
$locked=(Get-Content -Raw (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json')|ConvertFrom-Json).exeSha256
if ((Get-FileHash $stock).Hash -ine $locked) { throw 'Unexpected runtime.' }
$stage=[IO.Directory]::CreateDirectory((Join-Path $run 'player')).FullName
$observer=Join-Path $stage 'test_player_direct_url_engine.exe'
[IO.File]::Copy((Join-Path $build 'test_player_direct_url_engine.exe'),$observer)
$codec=Join-Path ([IO.Directory]::CreateDirectory((Join-Path $stage 'runtime')).FullName) 'mpv.exe'
[IO.File]::Copy($stock,$codec)
$cases=[Collections.Generic.List[object]]::new()
$receipt=[ordered]@{status='NOT_TESTED';utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();
    release=(Get-FileHash (Join-Path $build 'Lightweight Player.exe')).Hash;observer=(Get-FileHash $observer).Hash;
    runtime=$locked;harness=(Get-FileHash $PSCommandPath).Hash;cases=$cases}
$tools=Open-Phase0Tools $BinDirectory
try {
    $fixture=Join-Path $run 'generated.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi',
        '-i','testsrc2=s=192x108:r=10:d=8','-an','-c:v','libx264','-threads','2','-g','10','-pix_fmt','yuv420p',
        '-movflags','+faststart',$fixture))
    $receipt.generated=(Get-FileHash $fixture).Hash
    foreach ($phase in 'live-stop','live-replace','live-timeout') {
        $folder=[IO.Directory]::CreateDirectory((Join-Path $run $phase)).FullName
        [void][IO.Directory]::CreateDirectory((Join-Path $folder 'profile'))
        [IO.File]::WriteAllText((Join-Path $folder 'direct-engine.fixture'),'generated')
        [IO.File]::Copy($fixture,(Join-Path $folder 'local.mp4'))
        $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
        $client=$engine=$null
        try {
            $listener.Start(1)
            $start=[Diagnostics.ProcessStartInfo]::new($observer,($phase+' '+$listener.LocalEndpoint.Port))
            $start.WorkingDirectory=$folder
            $start.CreateNoWindow=$true
            $start.UseShellExecute=$false
            $start.RedirectStandardOutput=$start.RedirectStandardError=$true
            $engine=[Diagnostics.Process]::Start($start)
            $output=$engine.StandardOutput.ReadToEndAsync()
            $errors=$engine.StandardError.ReadToEndAsync()
            $accept=$listener.BeginAcceptTcpClient($null,$null)
            if (!$accept.AsyncWaitHandle.WaitOne(8000)) { throw 'No local RTMP client.' }
            $client=$listener.EndAcceptTcpClient($accept)
            $stream=$client.GetStream()
            $stream.ReadTimeout=6000
            $hello=New-Object byte[] 1537
            $got=0
            while ($got -lt $hello.Length) {
                $n=$stream.Read($hello,$got,$hello.Length-$got)
                if (!$n) { throw 'Incomplete RTMP handshake.' }
                $got+=$n
            }
            if ($hello[0] -ne 3) { throw 'Unexpected handshake version.' }
            [IO.File]::WriteAllText((Join-Path $folder 'server-ready.signal'),'ready')
            # Deliberately do not send S0/S1/S2, so the real client remains inside its network read.
            if (!$engine.WaitForExit(26000)) { throw 'Silent-origin test timeout.' }
            if ($engine.ExitCode -ne 0) { throw ('Hidden engine failed: '+$errors.Result.Trim()) }
            $timing=[regex]::Match($output.Result,'observedMs=(\d+)')
            if (!$timing.Success) { throw 'Missing engine observation.' }
            $stream.ReadTimeout=2500
            try { $ended=($stream.Read($hello,0,1) -eq 0) } catch [IO.IOException] {
                $inner=$_.Exception.InnerException
                while ($inner -and $inner -isnot [Net.Sockets.SocketException]) { $inner=$inner.InnerException }
                $ended=$inner -and $inner.SocketErrorCode -in 'ConnectionReset','ConnectionAborted'
            }
            if (!$ended -or $listener.Pending()) { throw 'Network client remained connected or retried.' }
            $survivors=@(Get-Process -Name mpv -ErrorAction SilentlyContinue | Where-Object Path -eq $codec)
            if ($survivors) { throw 'Disposable runtime survived shutdown.' }
            $cases.Add([ordered]@{phase=$phase;observedMs=[int]$timing.Groups[1].Value;
                socketReleased=$true;survivingRuntime=0;status='PASS'})
        } finally {
            if ($client) { $client.Dispose() }
            $listener.Stop()
            if ($engine) {
                if (!$engine.HasExited) { $engine.Kill();[void]$engine.WaitForExit(2500) }
                $engine.Dispose()
            }
        }
    }
    $receipt.status='PASS'
} catch { $receipt.status='FAIL';throw }
finally {
    foreach ($tool in $tools.Values) { $tool.Dispose() }
    Write-Phase0Json (Join-Path $run 'result.json') $receipt
    Write-Output $run
}
