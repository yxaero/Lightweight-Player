#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$Binary,
    [Parameter(Mandatory)][ValidatePattern('^[A-Fa-f0-9]{64}$')][string]$BinarySha256,
    [Parameter(Mandatory)][string[]]$ProbeArguments,
    [Parameter(Mandatory)][string]$EnvironmentRecord,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [ValidatePattern('^[A-Fa-f0-9]{64}$')][string]$SourceSha256,
    [switch]$ObserveVplRuntime
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
$image=Get-Phase0LocalItem $Binary
$environmentFile=Get-Phase0LocalItem $EnvironmentRecord
if ($environmentFile.Length -gt 4MB) { throw 'Environment record exceeds four MiB.' }
$environment=[IO.File]::ReadAllText($environmentFile.FullName) | ConvertFrom-Json
if (!$environment.private -or !$environment.machine.alias -or !$environment.inventory.manifestSha256) { throw 'Expected a private HW-001 environment record.' }
$lock=$image.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
try {
    if ((Get-FileHash -InputStream $lock).Hash -ne $BinarySha256) {throw 'Native executable does not match the pinned build.'}
    $run=New-Phase0Run $PrivateDirectory 'native'
    $info=[Diagnostics.ProcessStartInfo]::new()
    $info.FileName=$image.FullName
    $info.WorkingDirectory=$run
    $info.UseShellExecute=$false
    $info.CreateNoWindow=$true
    $info.RedirectStandardOutput=$true
    $info.RedirectStandardError=$true
    $info.StandardOutputEncoding=[Text.Encoding]::UTF8
    $info.Arguments=(@(foreach($a in $ProbeArguments) {
        if($a.Contains('"') -or $a.EndsWith('\')) {throw 'Invalid probe argument.'}
        '"'+$a+'"'
    }) -join ' ')
    $proc=[Diagnostics.Process]::Start($info)
    try {
        $out=$proc.StandardOutput.ReadToEndAsync()
        $err=$proc.StandardError.ReadToEndAsync()
        $waitMs=120000
        if($ObserveVplRuntime){
            # Inspect only this child. This witness identifies the Intel x64 VPL runtime
            # seen in its module list; the probe reports the selected implementation.
            $watch=[Diagnostics.Stopwatch]::StartNew()
            $runtime=[ordered]@{status='NOT_TESTED';pid=$proc.Id;path=$null;sha256=$null;fileVersion=$null;
                reason='Intel x64 VPL runtime was not observed in the child module list.'}
            while(!$proc.HasExited -and $watch.ElapsedMilliseconds -lt 10000){
                try{
                    $proc.Refresh()
                    $module=@($proc.Modules | Where-Object ModuleName -ieq 'libmfx64-gen.dll' | Select-Object -First 1)
                    if($module.Count){
                        $dll=Get-Item -LiteralPath $module[0].FileName -ErrorAction Stop
                        $runtime.path=$dll.FullName
                        $runtime.sha256=(Get-FileHash -LiteralPath $dll.FullName -ErrorAction Stop).Hash
                        $runtime.fileVersion=$dll.VersionInfo.FileVersion
                        $runtime.status='PASS'; $runtime.reason=$null
                        break
                    }
                }catch [System.ComponentModel.Win32Exception]{
                    $runtime.reason=$_.Exception.Message
                }catch [System.InvalidOperationException]{
                    $runtime.reason=$_.Exception.Message
                }
                if($proc.WaitForExit(5)){break}
            }
            $waitMs=[Math]::Max(0,120000-[int]$watch.ElapsedMilliseconds)
        }
        if (!$proc.WaitForExit($waitMs)) {throw 'Native probe exceeded 120 seconds.'}
        $exit=$proc.ExitCode
        $actual=$out.Result | ConvertFrom-Json
        if (!$actual.status) {throw 'Native process did not produce a diagnostic status.'}
        [IO.File]::WriteAllText((Join-Path $run 'native.json'),$out.Result,[Text.UTF8Encoding]::new($false))
        $data=[ordered]@{schemaVersion=1; private=$true; collectedUtc=[datetime]::UtcNow.ToString('o');
            machineAlias=$environment.machine.alias; environmentRecord=$environmentFile.FullName; environmentSha256=(Get-FileHash -LiteralPath $environmentFile.FullName).Hash;
            probeSha256=$BinarySha256; arguments=$ProbeArguments; exitCode=$exit; stderr=$err.Result; result=$actual}
        if($SourceSha256){$data.sourceSha256=$SourceSha256}
        if($ObserveVplRuntime){$data.vplRuntime=$runtime}
        $path=Join-Path $run 'report.json'
        Write-Phase0Json $path $data
        $path
    } finally {if (!$proc.HasExited){$proc.Kill(); $proc.WaitForExit()}; $proc.Dispose()}
} finally {$lock.Dispose()}
