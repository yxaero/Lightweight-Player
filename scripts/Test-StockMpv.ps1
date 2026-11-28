#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$MpvPath,[Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][ValidatePattern('^[A-Fa-f0-9]{64}$')][string]$SourceSha256,
    [Parameter(Mandatory)][string]$PrivateDirectory,[Parameter(Mandatory)][string]$AdapterName,
    [ValidateSet('no','d3d11va','d3d11va-copy','qsv','qsv-copy')][string[]]$Modes=@('no','d3d11va','d3d11va-copy','qsv','qsv-copy')
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
$image=Get-Phase0LocalItem $MpvPath
$source=Get-Phase0LocalItem $ClipPath
$pin=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'stock-mpv-lock.json'))|ConvertFrom-Json
$imageLock=$image.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
try {
    if((Get-FileHash -InputStream $imageLock).Hash -ne $pin.exeSha256){throw 'mpv binary differs from diagnostic pin.'}
    $lock=$source.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try {
        if((Get-FileHash -InputStream $lock).Hash -ne $SourceSha256){throw 'Source changed.'}
        $dir=New-Phase0Run $PrivateDirectory 'mpv'
        $observer=Join-Path $PSScriptRoot 'mpv-observe.lua'
        $rows=@(foreach($mode in $Modes){
            $log=Join-Path $dir ($mode+'.log')
            $argv=@('--player-operation-mode=cplayer','--no-config','--idle=no','--keep-open=no','--no-terminal','--load-scripts=no','--ytdl=no','--sub-auto=no','--cover-art-auto=no',
                '--audio=no','--sub=no','--osc=no','--osd-level=0','--save-position-on-quit=no','--geometry=960x540',
                '--title=Phase 0 stock mpv diagnostic','--vo=gpu-next','--gpu-api=d3d11','--gpu-context=d3d11',
                ('--d3d11-adapter='+$AdapterName),('--hwdec='+$mode))+
                @(if($mode -ne 'no'){'--hwdec-software-fallback=no'})+@(
                ('--script='+$observer),('--log-file='+$log),'--length=20','--',$source.FullName)
            $info=[Diagnostics.ProcessStartInfo]::new()
            $info.FileName=$image.FullName;$info.WorkingDirectory=$dir;$info.CreateNoWindow=$true;$info.UseShellExecute=$false
            $info.Arguments=(@(foreach($arg in $argv){if($arg.Contains('"') -or $arg.EndsWith('\')){throw 'Invalid mpv argument.'};'"'+$arg+'"'}) -join ' ')
            $proc=[Diagnostics.Process]::Start($info)
            try {
                $timedOut=!$proc.WaitForExit(45000)
                $exit=if(!$timedOut){$proc.ExitCode}
            } finally {if(!$proc.HasExited){$proc.Kill();$proc.WaitForExit()};$proc.Dispose()}
            $row=& (Join-Path $PSScriptRoot 'Read-StockMpvMode.ps1') -Log $log -Mode $mode -ExitCode $exit -TimedOut $timedOut
            $row.arguments=$argv
            $row
        })
        $out=Join-Path $dir 'comparison.json'
        Write-Phase0Json $out ([ordered]@{private=$true;sourceSha256=$SourceSha256;mpvSha256=$pin.exeSha256;observerSha256=(Get-FileHash -LiteralPath $observer).Hash;results=$rows})
        $out
    } finally {$lock.Dispose()}
} finally {$imageLock.Dispose()}
