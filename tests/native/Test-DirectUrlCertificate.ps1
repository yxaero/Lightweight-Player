#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'direct-url-certificate'
$stage=(New-Item -ItemType Directory -Path (Join-Path $run 'temp')).FullName
$exe=(Get-Phase0LocalItem (Join-Path $BuildDirectory 'test_player_direct_url.exe')).FullName
$receipt=[ordered]@{status='NOT_TESTED';utc=[DateTime]::UtcNow.ToString('o')
    windows=[Environment]::OSVersion.Version.ToString();runner=(Get-FileHash $PSCommandPath).Hash
    hostBinary=(Get-FileHash $exe).Hash;trustStoreChanged=$false;connections=0;httpBytes=0}
$key=$leaf=$serverCert=$listener=$client=$stream=$process=$null
try {
    $key=[Security.Cryptography.RSACng]::new(2048)
    $request=[Security.Cryptography.X509Certificates.CertificateRequest]::new(
        'CN=127.0.0.1',$key,[Security.Cryptography.HashAlgorithmName]::SHA256,
        [Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $san=[Security.Cryptography.X509Certificates.SubjectAlternativeNameBuilder]::new()
    $san.AddIpAddress([Net.IPAddress]::Loopback)
    $request.CertificateExtensions.Add($san.Build())
    $leaf=$request.CreateSelfSigned([DateTimeOffset]::UtcNow.AddMinutes(-5),[DateTimeOffset]::UtcNow.AddHours(1))
    # Schannel needs a server key it can acquire by name. This import owns a
    # temporary key container, deleted on Dispose. No certificate store is opened.
    $password=[Guid]::NewGuid().ToString('N')
    $serverCert=[Security.Cryptography.X509Certificates.X509Certificate2]::new(
        $leaf.Export([Security.Cryptography.X509Certificates.X509ContentType]::Pfx,$password),$password)
    $receipt.fixtureCertificate=$serverCert.Thumbprint
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
    $listener.Start(1)
    $accept=$listener.BeginAcceptTcpClient($null,$null)
    $start=[Diagnostics.ProcessStartInfo]::new($exe,('--expect-tls-rejection '+$listener.LocalEndpoint.Port))
    $start.UseShellExecute=$false
    $start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$start.RedirectStandardError=$true
    $start.EnvironmentVariables['TEMP']=$start.EnvironmentVariables['TMP']=$stage
    $process=[Diagnostics.Process]::Start($start)
    if(!$accept.AsyncWaitHandle.WaitOne(6000)){throw 'The local HTTPS test client did not connect.'}
    $client=$listener.EndAcceptTcpClient($accept)
    $receipt.connections++
    $stream=[Net.Security.SslStream]::new($client.GetStream(),$false)
    $handshake=$stream.BeginAuthenticateAsServer($serverCert,$false,[Security.Authentication.SslProtocols]::Tls12,$false,$null,$null)
    if(!$handshake.AsyncWaitHandle.WaitOne(6000)){throw 'The loopback TLS handshake exceeded its bound.'}
    try {$stream.EndAuthenticateAsServer($handshake)} catch [System.Management.Automation.MethodInvocationException] {
        $receipt.serverObservedHandshakeTermination=$true
    }
    if($stream.IsAuthenticated){
        $stream.ReadTimeout=2000
        $one=New-Object byte[] 1
        try {$receipt.httpBytes=$stream.Read($one,0,1)} catch [System.Management.Automation.MethodInvocationException] {}
        if($receipt.httpBytes){throw 'The test client sent application data after the untrusted certificate.'}
    }
    if(!$process.WaitForExit(8500)){throw 'The local HTTPS test client exceeded its bound.'}
    $receipt.clientExit=$process.ExitCode
    $receipt.clientResult=$process.StandardOutput.ReadToEnd().Trim()
    $receipt.stagedFiles=@(Get-ChildItem -LiteralPath $stage -Force).Count
    if($process.ExitCode -ne 0 -or $receipt.stagedFiles -ne 0){throw 'The native client failed its certificate validation or temporary-file check.'}
    $receipt.status='PASS'
} catch {$receipt.status='FAIL';throw}
finally {
    if($stream){$stream.Dispose()}
    if($client){$client.Dispose()}
    if($listener){$listener.Stop()}
    if($process){
        if(!$process.HasExited){$process.Kill();[void]$process.WaitForExit(2500)}
        $process.Dispose()
    }
    if($serverCert){$serverCert.Dispose()}
    if($leaf){$leaf.Dispose()}
    if($key){$key.Dispose()}
    Write-Phase0Json (Join-Path $run 'result.json') $receipt
    Write-Output $run
}
