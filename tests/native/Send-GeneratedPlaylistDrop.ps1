#requires -Version 5.1
param([Parameter(Mandatory)][string]$Payload)
$ErrorActionPreference='Stop'
$f=Get-Item -LiteralPath $Payload
if($f.Name -ne 'generated-drop.json' -or $f.Directory.Name -notmatch '^explicit-playlist-[a-f0-9]{32}$'){throw 'Expected disposable explicit playlist inputs.'}
$request=[IO.File]::ReadAllText($f.FullName,[Text.Encoding]::UTF8)|ConvertFrom-Json
$base=$f.Directory.FullName+'\'
foreach($path in $request.paths){
    if(![IO.Path]::GetFullPath($path).StartsWith($base,[StringComparison]::OrdinalIgnoreCase)){throw 'The synthetic drop contains an unrelated path.'}
}
$player=[Diagnostics.Process]::GetProcessById($request.playerPid)
try{
    if($player.MainWindowHandle.ToInt64() -ne $request.hwnd -or $player.ProcessName -notin 'Lightweight Player','resume-ui-observer'){throw 'The generated player identity changed.'}
    Add-Type -Path (Join-Path $PSScriptRoot 'ExplicitPlaylistWindows.cs') -ReferencedAssemblies System.Windows.Forms.dll,System.Drawing.dll
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    if($request.mode -eq 'calibrate'){[Console]::WriteLine([ExplicitPlaylistWindows]::Calibrate($player.MainWindowHandle,$player.Id,[string[]]$request.paths))}
    else{[Console]::WriteLine([ExplicitPlaylistWindows]::Drop($player.MainWindowHandle,$player.Id,[string[]]$request.paths,($request.mode -eq 'owner')))}
}catch{[Console]::Error.WriteLine($_.Exception.GetBaseException().Message);exit 1}finally{$player.Dispose()}
