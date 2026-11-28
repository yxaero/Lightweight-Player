#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ManifestPath,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]{1,40}$')][string]$MachineAlias,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
$inputFile = Get-Phase0LocalItem $ManifestPath
$manifestLock = $inputFile.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
try {
    if ($manifestLock.Length -gt 4MB) { throw 'Input manifest exceeds four MiB.' }
    $manifestHash = (Get-FileHash -InputStream $manifestLock).Hash
    $inputManifest = [IO.File]::ReadAllText($inputFile.FullName) | ConvertFrom-Json
    if ($inputManifest.schemaVersion -ne 1 -or $inputManifest.private -ne $true -or
        $inputManifest.samples -isnot [array] -or !$inputManifest.samples.Count -or $inputManifest.samples.Count -gt 1024 -or
        $inputManifest.classificationStatus -notin 'PASS','FAIL','BLOCKED','NOT_TESTED','SKIPPED') {
        throw 'Expected a bounded private HW-000 manifest with a classification status and samples.'
    }
    $ids = @{}
    $inventory = @(foreach ($s in $inputManifest.samples) {
        if ($s.id -notmatch '^sample-[0-9]{3,}$' -or $ids.ContainsKey($s.id) -or
            $s.source -notin 'real_owner_clip','synthetic' -or $s.sha256 -notmatch '^[a-fA-F0-9]{64}$') {
            throw 'Input manifest has an invalid sample identity or duplicate ID.'
        }
        $ids[$s.id] = $true
        $s | Select-Object id,source,sha256,kind,codec,profile,level,pixelFormat,chroma,bitDepth,width,height,frameRate,timeBase,gop
    })
    $tools = Open-Phase0Tools $BinDirectory
    try {
        $ff = $tools['ffmpeg.exe'].Name
        $fp = $tools['ffprobe.exe'].Name
        $driverSource = 'Win32_VideoController'
        try {
            $adapters = @(Get-CimInstance Win32_VideoController -OperationTimeoutSec 5 | Select-Object Name,DriverVersion,PNPDeviceID,CurrentHorizontalResolution,CurrentVerticalResolution)
            if (!$adapters.Count) { throw 'No CIM adapter rows.' }
        } catch {
            $driverSource = 'Display class registry entries. Device presence and current routing unconfirmed.'
            $classPath = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
            $adapters = @(foreach ($key in (Get-ChildItem -LiteralPath $classPath -ErrorAction SilentlyContinue | Where-Object PSChildName -match '^\d{4}$')) {
                $d = Get-ItemProperty -LiteralPath $key.PSPath
                [pscustomobject]@{ Name=$d.DriverDesc; DriverVersion=$d.DriverVersion; PNPDeviceID=$d.MatchingDeviceId }
            })
            if (!$adapters.Count) { $driverSource = 'CIM and the registry did not provide display adapter evidence.' }
        }
        $os = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
        $bios = Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS' -ErrorAction SilentlyContinue
        $dispatcher = Get-Item -LiteralPath (Join-Path ([Environment]::SystemDirectory) 'libvpl.dll') -ErrorAction SilentlyContinue
        $mpv = Get-Command mpv.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        $power = try {
            Add-Type -AssemblyName System.Windows.Forms
            [Windows.Forms.SystemInformation]::PowerStatus.PowerLineStatus.ToString()
        } catch { 'Unavailable from Windows PowerStatus' }
        $code = [ordered]@{}
        foreach ($name in 'Collect-Hw001.ps1','Phase0.Common.ps1','phase0-media-tools.json','hw000-tools.json') {
            $code[$name] = (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name)).Hash
        }
        $record = [ordered]@{
            schemaVersion=1; private=$true; collectedUtc=[datetime]::UtcNow.ToString('o')
            machine=[ordered]@{alias=$MachineAlias; osBuild=($os.CurrentBuild+'.'+$os.UBR); edition=$os.EditionID;
                driverSource=$driverSource; adapters=$adapters; bios=$bios.BIOSVersion;
                biosSource='System BIOS registry value when available, null when inaccessible or absent.'; powerLine=$power;
                adapterLuid=$null; displayRoute=$null; reason='DXGI LUID and display routing require a separate DXGI observation.'}
            build=[ordered]@{commit=$null; revisionSource='Script snapshot identified by SHA-256'; sha256=$code;
                powershell=$PSVersionTable.PSVersion.ToString(); compiler=$null; windowsSdk=$null; reason='Interpreted collector'}
            tools=[ordered]@{ffmpeg=(Invoke-Phase0Tool $ff @('-version')).Trim(); ffprobe=(Invoke-Phase0Tool $fp @('-version')).Trim();
                ffmpegSha256=(Get-FileHash -LiteralPath $ff).Hash; ffprobeSha256=(Get-FileHash -LiteralPath $fp).Hash;
                compiledHwaccels=(Invoke-Phase0Tool $ff @('-hide_banner','-hwaccels')).Trim();
                vplDispatcherFileVersion=$dispatcher.VersionInfo.FileVersion; vplRuntime=$null;
                runtimeReason='System32 dispatcher file version when present. Loaded decoder implementation has not been queried.';
                mpvFileVersion=$mpv.FileVersionInfo.FileVersion; mpvSource='First mpv.exe on PATH, if present. No playback invocation.'}
            inventory=[ordered]@{manifestSha256=$manifestHash; classificationStatus=$inputManifest.classificationStatus;
                ownerAcceptance=$inputManifest.ownerAcceptance; samples=$inventory}
            decodeStatus='NOT_TESTED'; renderStatus='NOT_TESTED'; powerStatus='NOT_TESTED'
        }
        $run = New-Phase0Run $PrivateDirectory 'hw001'
        $out = Join-Path $run 'environment.json'
        Write-Phase0Json $out $record
        $out
    } finally { foreach ($h in $tools.Values) { $h.Dispose() } }
} finally { $manifestLock.Dispose() }
