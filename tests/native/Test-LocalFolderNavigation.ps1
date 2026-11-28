#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$PrepareOnly,
    [switch]$SwitchesOnly
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run = New-Phase0Run $PrivateDirectory 'folder-nav'
$tools = Open-Phase0Tools $BinDirectory
$a = [IO.Directory]::CreateDirectory((Join-Path $run 'A')).FullName
$b = [IO.Directory]::CreateDirectory((Join-Path $run 'B')).FullName
$single = [IO.Directory]::CreateDirectory((Join-Path $run 'single')).FullName
$empty = [IO.Directory]::CreateDirectory((Join-Path $run 'empty')).FullName
$ending = [IO.Directory]::CreateDirectory((Join-Path $run 'ending')).FullName
$large = [IO.Directory]::CreateDirectory((Join-Path $run 'large')).FullName
$reference = [IO.Directory]::CreateDirectory((Join-Path $run 'reference')).FullName
$unicode = 'C3 ' + [char]0x03a9 + ' & clip.mp4'
$clips = [ordered]@{}
$cases = [Collections.Generic.List[object]]::new()
$sources = [Collections.Generic.List[object]]::new()
$proc = $null
$window = [IntPtr]::Zero
$report = [ordered]@{test='local-folder-navigation'; runner=$env:PROCESSOR_ARCHITECTURE; windows=[Environment]::OSVersion.Version.ToString();utc=[DateTime]::UtcNow.ToString('o'); cases=$cases; observations=$sources}

function Generate([string]$id, [string]$folder, [string]$name, [int]$x, [int]$seconds=45) {
    $path = Join-Path $folder $name
    $filter = "color=c=navy:size=384x216:rate=12:duration=$seconds,drawbox=x=${x}:y=30:w=24:h=156:color=magenta:t=fill"
    $title = "Generated navigation marker $id"
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-threads','2','-preset','ultrafast','-pix_fmt','yuv420p','-metadata',("title="+$title),$path))
    $clips[$id] = [ordered]@{path=$path; title=$title; marker=($x+11.5)/384.0}
}
function SourceDigest {
    $all = [ordered]@{}
    foreach ($folder in $a,$b,$single,$empty,$ending,$large,$reference) {
        foreach ($path in [IO.Directory]::GetFiles($folder,'*',[IO.SearchOption]::AllDirectories)) {
            $file = [IO.FileInfo]::new($path)
            if ($file.Extension -eq '.tmp') {continue}
            $all[$path.Substring($run.Length+1)] = (Get-FileHash -LiteralPath $path).Hash + '/' + $file.LastWriteTimeUtc.Ticks
        }
    }
    return $all
}
function WaitUntil([scriptblock]$check,[string]$message,[int]$ms=9000) {
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do {
        if (& $check) {return}
        Start-Sleep -Milliseconds 90
    } while ($timer.ElapsedMilliseconds -lt $ms)
    throw $message
}
function Focus {
    WaitUntil { [PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) } 'The launched player did not acquire focus.' 3500
}
function Launch([string]$path) {
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe
    $start.WorkingDirectory=Split-Path -Parent $exe
    $start.UseShellExecute=$false
    $start.Arguments='"'+$path+'"'
    $script:proc=[Diagnostics.Process]::Start($start)
    WaitUntil { $script:window=[PlayerReviewWindows]::MainWindow($proc.Id); $window -ne [IntPtr]::Zero } 'The launched player did not create a main window.'
    Focus
}
function Key([int]$code,[int]$mods=0,[int]$downs=1) {
    Focus
    [PlayerReviewWindows]::Press($window,$proc.Id,$mods,$code,$downs)
}
function Observed([string]$id,[bool]$retain=$true) {
    $clip=$clips[$id]
    Focus
    WaitUntil { $proc.Refresh(); $proc.MainWindowTitle.Contains($clip.title) } ("Generated embedded title missing for " + $id)
    $sample=@{value=-1.0;err=''}
    WaitUntil {
        try { $sample.value=[PlayerReviewWindows]::Marker($window,$proc.Id); [Math]::Abs($sample.value-$clip.marker) -lt 0.085 }
        catch {$sample.err=$_.Exception.GetBaseException().Message; $false}
    } ("Generated picture marker missing for " + $id)
    if ($retain) {
        $sources.Add([ordered]@{expected=$id;embeddedTitleVerified=$true;expectedMarker=[Math]::Round($clip.marker,3);observedMarker=[Math]::Round($sample.value,3)})
    }
}
function Dialog {
    WaitUntil { [PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero } 'The owned common dialog did not open.' 5500
    return [PlayerReviewWindows]::Dialog($window,$proc.Id)
}
function Choose([string]$path,[bool]$folder) {
    $dlg=Dialog
    Start-Sleep -Milliseconds 250
    if ($folder -and [PlayerReviewWindows]::OwnedDialogTitle($window,$proc.Id,$dlg) -ne 'Open media folder') {throw 'The expected native folder chooser was missing.'}
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$path)
    Start-Sleep -Milliseconds 550
    if ([PlayerReviewWindows]::Dialog($window,$proc.Id) -eq $dlg) {[PlayerReviewWindows]::DialogButton($window,$proc.Id,$dlg,1)}
    WaitUntil { [PlayerReviewWindows]::Dialog($window,$proc.Id) -ne $dlg } 'The folder or file selection did not complete.' 4500
}
function OpenFile([string]$id) {Key 0x4f 1; Choose $clips[$id].path $false; Observed $id}
function OpenMenu([bool]$children) {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitUntil { $null -ne [FolderNavigationMenu]::Read($proc.Id,400) } 'Open folder is missing from the player menu.' 3500
    if ($children) {
        if ($null -eq [FolderNavigationMenu]::Read($proc.Id,401)) {
            WaitUntil { [FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true) } 'The folder navigation submenu could not be clicked.' 2500
        }
        WaitUntil { $null -ne [FolderNavigationMenu]::Read($proc.Id,401) } 'The native submenu did not expose previous and next actions.' 3500
    }
}
function MenuRow([int]$id,[bool]$enabled,[string]$name) {
    $row=[FolderNavigationMenu]::Read($proc.Id,$id)
    if ($null -eq $row -or $row.Enabled -ne $enabled -or ($name -and !$row.Text.Replace('&&','&').Contains($name))) {
        throw ("Unexpected navigation menu state or generated filename for command " + $id)
    }
}
function Dismiss {
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitUntil { $null -eq [FolderNavigationMenu]::Read($proc.Id,400) } 'The owned player menu stayed open.' 2000
}
function SelectMenu([int]$id) {
    if (![FolderNavigationMenu]::PointAt($window,$proc.Id,$id,$true)) {throw 'Could not select the enabled native menu item.'}
}
function ClosePlayer {
    if ($null -eq $proc) {return}
    if (!$proc.HasExited) {
        [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        if (!$proc.WaitForExit(7000)) {throw 'The launched player did not exit on WM_CLOSE.'}
    }
    $proc.Dispose()
    $script:proc=$null
    $script:window=[IntPtr]::Zero
}
function Case([string]$name,[scriptblock]$action) {
    try {& $action; $cases.Add([ordered]@{id=$name;status='PASS'})}
    catch {
        $testLines=@([regex]::Matches($_.ScriptStackTrace, 'line (\d+)') | ForEach-Object {$_.Groups[1].Value})
        $cases.Add([ordered]@{id=$name;status='FAIL';detail=$_.Exception.GetBaseException().Message;lines=$testLines})
        if ($proc -and !$proc.HasExited) {
            [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
            [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
            Start-Sleep -Milliseconds 350
        }
    }
}
function RunSwitches {
    $route=@('A2','A3','A10','A20','A10','A3')
    $elapsed=[Collections.Generic.List[long]]::new()
    $checkpoints=[Collections.Generic.List[object]]::new()
    $children=@{}
    $report.endurance=[ordered]@{requested=100;completed=0;failedAt=$null;childCount=0;playerExited=$false;allChildrenExited=$false;checkpoints=$checkpoints}
    try {
        Observed 'A2'
        for ($i=1;$i -le 100;$i++) {
            $slot=$i % $route.Count
            $id=$route[$slot]
            $key=if ($slot -in 1,2,3) {0x22} else {0x21}
            try {
                $timer=[Diagnostics.Stopwatch]::StartNew()
                Key $key
                $retain=($i -eq 1 -or $i % 10 -eq 0)
                Observed $id $retain
                $elapsed.Add($timer.ElapsedMilliseconds)
                $parentId=$proc.Id
                $owned=@(Get-CimInstance Win32_Process -Filter "ParentProcessId=$parentId AND Name='mpv.exe'" | Where-Object {$_.ExecutablePath -eq [IO.Path]::GetFullPath($runtime)})
                if ($owned.Count -ne 1) {throw 'The verified source did not have exactly one current playback child.'}
                $child=[Diagnostics.Process]::GetProcessById($owned[0].ProcessId)
                try {
                    # Hold the process object to detect actual exit even if Windows later reuses its PID.
                    [void]$child.Handle
                    $identity=[string]$child.Id+'/'+$child.StartTime.ToUniversalTime().Ticks
                    if (!$children.ContainsKey($identity)) {$children[$identity]=$child; $child=$null}
                } finally {if ($child) {$child.Dispose()}}
                if ($retain) {
                    $proc.Refresh()
                    $checkpoints.Add([ordered]@{switch=$i;source=$id;playerHandles=$proc.HandleCount;playerPrivateBytes=$proc.PrivateMemorySize64})
                }
                $report.endurance.completed=$i
            } catch {
                $report.endurance.failedAt=$i
                throw ("Switch $i expected $id. " + $_.Exception.GetBaseException().Message)
            }
        }
        ClosePlayer
        $report.endurance.playerExited=$true
        foreach ($p in $children.Values) {
            if (!$p.WaitForExit(5000)) {throw 'An observed playback child survived owner close.'}
        }
        $report.endurance.allChildrenExited=$true
    } finally {
        $report.endurance.childCount=$children.Count
        foreach ($p in $children.Values) {$p.Dispose()}
        if ($elapsed.Count) {
            $sorted=@($elapsed | Sort-Object)
            $report.endurance.keyToIdentityMs=[ordered]@{median=$sorted[[int][Math]::Floor(($sorted.Count-1)/2)];p95=$sorted[[int]([Math]::Ceiling(.95*$sorted.Count)-1)];max=$sorted[-1]}
        }
    }
}
try {
    Generate 'A20' $a 'C20.mp4' 296
    Generate 'A10' $a 'C10.MP4' 214
    Generate 'A3' $a $unicode 129
    Generate 'A2' $a 'C2.mp4' 42
    Generate 'B2' $b 'B2.mp4' 233
    Generate 'B1' $b 'B1.mp4' 89
    Generate 'only' $single 'alone.mp4' 157
    Generate 'EOF' $ending 'end1.mp4' 64 2
    foreach ($ref in 'empty-reference','removed-reference') {
        $text=if ($ref -eq 'empty-reference') {'No supported media in this folder.'} else {'That file is no longer available.'}
        $path=Join-Path $reference ($ref+'.mp4')
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clips['B1'].path,'-c','copy','-metadata',("title="+$text),$path))
        $clips[$ref]=[ordered]@{path=$path;title=$text;marker=$clips['B1'].marker}
    }
    [IO.File]::Copy($clips['B1'].path,(Join-Path $ending 'end2.mp4'))
    [IO.File]::Copy($clips['A20'].path,(Join-Path $a 'C0002S03.MP4'))
    $nested=[IO.Directory]::CreateDirectory((Join-Path $a 'nested')).FullName
    [IO.File]::Copy($clips['A20'].path,(Join-Path $nested 'C4.mp4'))
    [IO.File]::WriteAllText((Join-Path $a 'C0002M01.XML'),'<test/>')
    [IO.File]::WriteAllText((Join-Path $a 'C4.txt'),'generated nonmedia')
    [IO.File]::WriteAllText((Join-Path $empty 'only.xml'),'<test/>')
    [IO.File]::Copy($clips['A10'].path,(Join-Path $large 'large1.mp4'))
    for ($i=0;$i -lt 2200;$i++) {[IO.File]::WriteAllText((Join-Path $large ("junk$i.tmp")),'')}
    $before=SourceDigest
    $report.fixtures=$before
    $report.ffmpegSha256=(Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash
    if ($PrepareOnly) {Write-Phase0Json (Join-Path $run 'fixtures.json') $report; return $run}
    $exe=(Get-Phase0LocalItem $Executable).FullName
    $report.playerSha256=(Get-FileHash -LiteralPath $exe).Hash
    $runtime=Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe'
    $report.runtimeSha256=(Get-FileHash -LiteralPath $runtime).Hash
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies 'System.Drawing.dll'
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    Launch $clips['A2'].path
    if ($SwitchesOnly) {
        Case 'NAV-100-SWITCHES' {RunSwitches}
    } else {
    Case 'NAV-ORDER-FILTER-COMMAND' {
        Observed 'A2'
        OpenMenu $true
        MenuRow 401 $false ''
        MenuRow 402 $true $unicode
        SelectMenu 402
        Observed 'A3'
        Key 0x22 0 5
        Observed 'A10'
        Key 0x22
        Observed 'A20'
        OpenMenu $true
        MenuRow 401 $true 'C10.MP4'
        MenuRow 402 $false ''
        Dismiss
        Key 0x22
        Start-Sleep -Milliseconds 650
        Observed 'A20'
        foreach ($id in 'A10','A3','A2') {Key 0x21; Observed $id}
        Key 0x21
        Key 0x27
        Start-Sleep -Milliseconds 450
        Observed 'A2'
        # Two completed key presses can arrive before either neighbor finishes opening.
        Key 0x22
        Key 0x22
        Observed 'A10'
    }
    Case 'NAV-FOLDER-PICK-CANCEL-EMPTY' {
        OpenFile 'empty-reference'
        $referenceMask=[FolderNavigationMenu]::CaptionMask($window,$proc.Id)
        OpenFile 'A2'
        Key 0x4f 3
        $dlg=Dialog
        WaitUntil { [PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$dlg) } 'The native chooser did not acquire keyboard focus.'
        [FolderNavigationMenu]::PageDownInDialog($window,$proc.Id,$dlg)
        Start-Sleep -Milliseconds 240
        [PlayerReviewWindows]::DialogButton($window,$proc.Id,$dlg,2)
        WaitUntil { [PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero } 'Canceled chooser stayed open.'
        Observed 'A2'
        OpenMenu $false
        SelectMenu 400
        Choose $b $true
        Observed 'B1'
        Key 0x22
        Observed 'B2'
        Key 0x4f 3
        Choose $empty $true
        WaitUntil { [FolderNavigationMenu]::CaptionMask($window,$proc.Id) -eq $referenceMask } 'The visible empty-folder notice did not match its reference words.' 1800
        Observed 'B2'
    }
    Case 'NAV-SINGLE-EOF' {
        OpenFile 'only'
        OpenMenu $true
        MenuRow 401 $false ''
        MenuRow 402 $false ''
        Dismiss
        Key 0x21
        Key 0x22
        Observed 'only'
        OpenFile 'EOF'
        Start-Sleep -Milliseconds 2600
        Observed 'EOF'
        Key 0x22
        Observed 'B1'
    }
    Case 'NAV-REMOVED' {
        OpenFile 'removed-reference'
        $referenceMask=[FolderNavigationMenu]::CaptionMask($window,$proc.Id)
        OpenFile 'A3'
        OpenMenu $true
        MenuRow 402 $true 'C10.MP4'
        $removed=Join-Path $run 'temporarily-removed.file'
        [IO.File]::Move($clips['A10'].path,$removed)
        try {
            SelectMenu 402
            WaitUntil { [FolderNavigationMenu]::CaptionMask($window,$proc.Id) -eq $referenceMask } 'The removed-file notice did not match its reference words.' 1800
            Observed 'A3'
            OpenMenu $true
            MenuRow 402 $true 'C20.mp4'
            SelectMenu 402
            Observed 'A20'
        } finally { [IO.File]::Move($removed,$clips['A10'].path) }
    }
    Case 'NAV-REPLACE-AND-CLOSE' {
        Key 0x4f 3
        Choose $large $true
        OpenFile 'B1'
        Start-Sleep -Milliseconds 750
        Key 0x22
        Observed 'B2'
        $procId=$proc.Id
        $engine=@(Get-CimInstance Win32_Process -Filter "ParentProcessId=$procId" | Where-Object { $_.ExecutablePath -eq $runtime -or $_.ExecutablePath -eq [IO.Path]::GetFullPath($runtime) })
        if ($engine.Count -ne 1) {throw 'Could not identify the generated source playback child.'}
        $child=[Diagnostics.Process]::GetProcessById($engine[0].ProcessId)
        try {
            [void]$child.Handle
            Key 0x21
            ClosePlayer
            if (!$child.WaitForExit(5000)) {throw 'The playback child survived owner close.'}
        } finally {$child.Dispose()}
    }
    }
    Case 'NAV-SOURCE-INTEGRITY' {
        $after=SourceDigest
        if ($before.Count -ne $after.Count) {throw 'Generated input inventory changed.'}
        foreach ($k in $before.Keys) {if ($before[$k] -ne $after[$k]) {throw 'Generated source digest or last-write timestamp changed.'}}
    }
} finally {
    try {ClosePlayer} finally {
        foreach ($handle in $tools.Values) {$handle.Dispose()}
        if (!$PrepareOnly) {Write-Phase0Json (Join-Path $run 'result.json') $report; Write-Output $run}
    }
}
if (@($cases | Where-Object status -ne 'PASS').Count) {throw 'One or more generated folder navigation cases failed. See private result.json.'}
