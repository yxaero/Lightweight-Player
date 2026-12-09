#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$runtimeExe = (Get-Phase0LocalItem $Runtime).FullName
$lock = Get-Content -Raw (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') | ConvertFrom-Json
if ((Get-FileHash -LiteralPath $runtimeExe).Hash -ine $lock.exeSha256) { throw 'Runtime mismatch.' }
$run = New-Phase0Run $PrivateDirectory 'rtmps-certificate'
$caFile = Join-Path $run 'fixture-public-certificate.pem'
$cases = [Collections.Generic.List[object]]::new()
$receipt = [ordered]@{ status='NOT_TESTED'; utc=[DateTime]::UtcNow.ToString('o'); runtime=$lock.exeSha256;
    harness=(Get-FileHash $PSCommandPath).Hash; windows=[Environment]::OSVersion.Version.ToString();
    trustStoreChanged=$false; cases=$cases }
$key=$leaf=$cert=$null
try {
    $key = [Security.Cryptography.RSACng]::new(2048)
    $req = [Security.Cryptography.X509Certificates.CertificateRequest]::new('CN=localhost',$key,
        [Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $san = [Security.Cryptography.X509Certificates.SubjectAlternativeNameBuilder]::new()
    $san.AddDnsName('localhost')
    $req.CertificateExtensions.Add($san.Build())
    $req.CertificateExtensions.Add([Security.Cryptography.X509Certificates.X509BasicConstraintsExtension]::new($true,$false,0,$true))
    $leaf = $req.CreateSelfSigned([DateTimeOffset]::UtcNow.AddMinutes(-5),[DateTimeOffset]::UtcNow.AddHours(1))
    $password=[Guid]::NewGuid().ToString('N')
    $cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new(
        $leaf.Export([Security.Cryptography.X509Certificates.X509ContentType]::Pfx,$password),$password)
    $pem = @('-----BEGIN CERTIFICATE-----',[Convert]::ToBase64String($cert.RawData,[Base64FormattingOptions]::InsertLineBreaks),
        '-----END CERTIFICATE-----') -join [Environment]::NewLine
    [IO.File]::WriteAllText($caFile,$pem+[Environment]::NewLine,[Text.Encoding]::ASCII)
    $frames=[IO.Directory]::CreateDirectory((Join-Path $run 'generated-frames')).FullName
    foreach ($case in 'untrusted','wrong-hostname','trusted') {
        $client=$stream=$process=$publisher=$upstream=$null
        $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
        try {
            $listener.Start(1)
            $accept=$listener.BeginAcceptTcpClient($null,$null)
            $name = if ($case -eq 'wrong-hostname') { '127.0.0.1' } else { 'localhost' }
            $options = '--no-config --load-scripts=no --ytdl=no --vo=null --ao=null --demuxer=lavf --demuxer-lavf-format=flv --demuxer-lavf-o=protocol_whitelist=none --network-timeout=0 --tls-verify=yes --stream-lavf-o=rw_timeout=12000000,rtmp_live=live,protocol_whitelist=[rtmp,rtmps,tls,tcp]'
            if ($case -ne 'untrusted') { $options += ' "--tls-ca-file='+$caFile+'"' }
            if ($case -eq 'trusted') {
                $options += ' --no-audio --vo=image --vo-image-format=png "--vo-image-outdir='+$frames+'" --frames=30'
            }
            $argsLine = $options+' rtmps://'+$name+':'+$listener.LocalEndpoint.Port+'/live/fixture'
            $start = [Diagnostics.ProcessStartInfo]::new($runtimeExe,$argsLine)
            $start.CreateNoWindow=$true
            $start.UseShellExecute=$false
            $start.RedirectStandardError=$start.RedirectStandardOutput=$true
            $process = [Diagnostics.Process]::Start($start)
            $stderr = $process.StandardError.ReadToEndAsync()
            $stdout = $process.StandardOutput.ReadToEndAsync()
            if (!$accept.AsyncWaitHandle.WaitOne(6000)) { throw 'The local RTMPS test did not connect.' }
            $client=$listener.EndAcceptTcpClient($accept)
            $stream=[Net.Security.SslStream]::new($client.GetStream(),$false)
            $handshake=$stream.BeginAuthenticateAsServer($cert,$false,[Security.Authentication.SslProtocols]::Tls12,$false,$null,$null)
            if (!$handshake.AsyncWaitHandle.WaitOne(6000)) { throw 'TLS handshake timeout.' }
            try { $stream.EndAuthenticateAsServer($handshake) } catch [System.Management.Automation.MethodInvocationException] {}
            $bytes=0
            if ($stream.IsAuthenticated) {
                $stream.ReadTimeout=2000
                $hello=New-Object byte[] 1537
                try { $bytes=$stream.Read($hello,0,$hello.Length) } catch [System.Management.Automation.MethodInvocationException] {}
            }
            $auth=$stream.IsAuthenticated
            if ($case -eq 'trusted' -and $auth -and $bytes -gt 0) {
                $publisher=& (Join-Path $PSScriptRoot 'Start-RtmpTestStream.ps1') -BinDirectory $BinDirectory -Marker fixture
                $upstream=[Net.Sockets.TcpClient]::new()
                $upstream.Connect([Net.IPAddress]::Loopback,$publisher.Port)
                $plain=$upstream.GetStream()
                $plain.Write($hello,0,$bytes)
                $requests=$stream.CopyToAsync($plain)
                $packets=$plain.CopyToAsync($stream)
                if (!$process.WaitForExit(18000) -or $process.ExitCode -ne 0) { throw 'Encrypted video did not decode.' }
                Add-Type -AssemblyName System.Drawing
                $red=$blue=0
                foreach ($file in [IO.Directory]::GetFiles($frames,'*.png')) {
                    $bitmap=[Drawing.Bitmap]::new($file)
                    try {
                        if ($bitmap.Width -ne 320 -or $bitmap.Height -ne 180) { throw 'Unexpected decoded size.' }
                        $pixel=$bitmap.GetPixel(160,90)
                        if ($pixel.R -gt 190 -and $pixel.B -lt 60) { $red++ }
                        elseif ($pixel.B -gt 190 -and $pixel.R -lt 60) { $blue++ }
                    } finally { $bitmap.Dispose() }
                }
                if (!$red -or !$blue) { throw 'Both generated colors were not decoded over TLS.' }
                $receipt.encryptedDecode=[ordered]@{status='PASS';scope='pinned headless runtime with fixture-only CA';
                    decodedRedFrames=$red;decodedBlueFrames=$blue;width=320;height=180}
            }
            $stream.Dispose()
            $stream=$null
            $client.Dispose()
            $client=$null
            if (!$process.WaitForExit(5000)) { throw 'Runtime did not exit on fixture close.' }
            $messages=$stderr.Result+$stdout.Result
            $good = if ($case -eq 'trusted') { $auth -and $bytes -gt 0 -and $hello[0] -eq 3 }
                    else { $bytes -eq 0 -and $messages -match 'certificate|TLS|handshake' }
            $cases.Add([ordered]@{ case=$case; tlsHandshake=$auth; applicationBytes=$bytes;
                status=$(if ($good) {'PASS'} else {'FAIL'}) })
            if (!$good) { throw 'Unexpected TLS validation outcome.' }
        } finally {
            if ($upstream) { $upstream.Dispose() }
            if ($publisher) {
                if (!$publisher.Process.HasExited) { $publisher.Process.Kill();[void]$publisher.Process.WaitForExit(2500) }
                $publisher.Process.Dispose()
            }
            if ($stream) { $stream.Dispose() }
            if ($client) { $client.Dispose() }
            $listener.Stop()
            if ($process) {
                if (!$process.HasExited) { $process.Kill(); [void]$process.WaitForExit(2500) }
                $process.Dispose()
            }
        }
    }
    $receipt.status='PASS'
} catch { $receipt.status='FAIL'; throw }
finally {
    if ($cert) { $cert.Dispose() }
    if ($leaf) { $leaf.Dispose() }
    if ($key) { $key.Dispose() }
    Write-Phase0Json (Join-Path $run 'result.json') $receipt
    Write-Output $run
}
