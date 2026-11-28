#requires -Version 5.1
# Reference samples and timestamps come from Read-StockSdrReference, outside the host.
function Test-EmbeddedInteger($Value) {
    $Value -is [int] -or $Value -is [long] -or $Value -is [uint32] -or $Value -is [uint64]
}

function Test-EmbeddedNumber($Value) {
    (Test-EmbeddedInteger $Value) -or $Value -is [decimal] -or
        ($Value -is [double] -and ![double]::IsNaN($Value) -and ![double]::IsInfinity($Value))
}

function Get-EmbeddedTraceFields([string]$Line) {
    $fields=@{}
    foreach ($m in [regex]::Matches($Line.Trim(),'(?:^| )([A-Za-z_]+)=([^ ]+)')) {
        if ($fields.ContainsKey($m.Groups[1].Value)) {throw 'Duplicate field in interop trace.'}
        $fields.Add($m.Groups[1].Value,$m.Groups[2].Value)
    }
    return $fields
}

function Measure-EmbeddedQsvLineage($HostRecord,$Reference,[string]$Codec) {
    $trace='libmpv_render/qsv-d3d11-m0'
    $decoder=@(foreach($e in $HostRecord.log){if($e[0] -ceq 'vd' -and $e[1] -clike 'MPQ decoded *'){Get-EmbeddedTraceFields $e[1]}})
    $active=@(foreach($e in $HostRecord.log){if($e[0] -ceq $trace){$e[1].Trim()}})
    $dev=@($active -clike 'MPQ device *'); $vp=@($active -clike 'MPQ vp *'); $map=@($active -clike 'MPQ map *')
    $result=[ordered]@{status='BLOCKED';decoderFrames=$decoder.Count;mappedFrames=$map.Count;completedGpuBlits=0;reason='Missing bridge evidence'}
    if (!$active.Count) {return [pscustomobject]$result}
    $result.status='FAIL'
    if ($dev.Count -ne 1 -or $vp.Count -ne 1 -or $active -clike 'MPQ reject *' -or !$map.Count -or
        $map.Count -gt 16 -or $decoder.Count -gt 16 -or $decoder.Count -lt $map.Count -or
        ($HostRecord.intent -cne 'close' -and ($decoder.Count -ne 16 -or $map.Count -ne 16))) {
        $result.reason='Incomplete or contradictory strict bridge trace'; return [pscustomobject]$result
    }
    $d=Get-EmbeddedTraceFields $dev[0]; $v=Get-EmbeddedTraceFields $vp[0]
    $fmt=switch($Reference.pixelFormat){yuv420p {'103'} yuv420p10le {'104'} yuv422p10le {'108'} default {''}}
    if ($d.luid -ine $HostRecord.adapterLuid -or $d.renderer -notmatch '^(?!0+$)[0-9a-f]+$' -or
        $d.derived -notmatch '^(?!0+$)[0-9a-f]+$' -or !$fmt -or $v.inputfmt -cne $fmt -or $v.outputfmt -cne '87' -or
        $v.in_cs -cne '8' -or $v.out_cs -cne '0' -or $v.out -notmatch '^(?!0+$)[0-9a-f]+$') {
        $result.reason='Invalid bridge device or SDR processor evidence'; return [pscustomobject]$result
    }
    for ($i=0;$i -lt $map.Count;$i++) {
        $a=$decoder[$i]; $b=Get-EmbeddedTraceFields $map[$i]
        $pts=0D
        $validPts=[decimal]::TryParse($b.pts,[Globalization.NumberStyles]::Float,[Globalization.CultureInfo]::InvariantCulture,[ref]$pts)
        if ($a.codec -cne ($Codec+'_qsv') -or $a.ticks -cne [string]$Reference.pts[$i] -or !$validPts -or
            [math]::Abs($pts*90000-$Reference.pts90k[$i]) -gt 1 -or $a.surface -notmatch '^(?!0+$)[0-9a-f]+$' -or
            $a.pool -notmatch '^(?!0+$)[0-9a-f]+$' -or $b.qsv -cne $a.surface -or $b.framepool -cne $a.pool -or
            $b.i -cne [string]($i+1) -or $b.parent -cne $d.renderer -or $b.renderer -cne $d.renderer -or
            $b.texdev -cne $d.renderer -or $b.derived -cne $d.derived -or $b.tex -notmatch '^(?!0+$)[0-9a-f]+$' -or
            $b.slice -notmatch '^\d{1,6}$' -or $b.array -notmatch '^[1-9]\d{0,5}$' -or [int]$b.slice -ge [int]$b.array -or
            $b.W -cne '384' -or $b.H -cne '64' -or $b.format -cne $fmt -or $b.vpout -cne $v.out -or
            $b.direct -cne 'READ|DIRECT' -or $b.blit -cne '1' -or $b.gpu_event -cne '1') {
            $result.reason="Conflicting decoder, texture, GPU or time evidence at source frame $i"; return [pscustomobject]$result
        }
        $result.completedGpuBlits++
    }
    $result.status='PASS'; $result.reason='Instrumented QSV surface mapped directly to same-device D3D11 VP input; completed blit to renderer texture'
    return [pscustomobject]$result
}

function Measure-EmbeddedMpvEvidence($HostRecord, $Reference, [string]$ExpectedLuid, [string]$Codec) {
    $frames=[Collections.Generic.List[object]]::new()
    $errors=[Collections.Generic.List[string]]::new()
    $selected=[Collections.Generic.List[string]]::new()
    if ($HostRecord.mode -cnotin 'no','qsv','qsv-copy','d3d11va','d3d11va-copy' -or
        $HostRecord.intent -cnotin 'steady','pixels','close') { $errors.Add('Unsupported requested route or diagnostic intent.') }
    $repeats=0; $redraws=0; $lastBegin=-1L; $lastPresent=-1L; $lastCount=$null
    $presents=@($HostRecord.presented | Where-Object { $null -ne $_ })
    if ($presents.Count -gt 512 -or @($HostRecord.events).Count -gt 8192) { throw 'Unbounded embedded evidence.' }
    foreach ($p in $presents) {
        if (!(Test-EmbeddedInteger $p.flags) -or [long]$p.flags -lt 0 -or [long]$p.flags -gt 15 -or
            !(Test-EmbeddedInteger $p.beginUs) -or !(Test-EmbeddedInteger $p.presentUs) -or
            $p.beginUs -lt 0 -or $p.beginUs -lt $lastBegin -or $p.presentUs -lt $p.beginUs -or
            $p.presentUs -lt $lastPresent -or !(Test-EmbeddedInteger $p.presentHr) -or $p.presentHr -ne 0 -or
            !(Test-EmbeddedInteger $p.renderRc) -or $p.renderRc -lt 0) {
            $errors.Add('Invalid render/present result, frame flags, or clock.')
            continue
        }
        if ($null -ne $p.presentCount) {
            if (!(Test-EmbeddedInteger $p.presentCount) -or $p.presentCount -lt 1 -or
                ($null -ne $lastCount -and $p.presentCount -ne $lastCount+1)) {
                $errors.Add('Invalid swap-chain presentation count.')
            }
            $lastCount=$p.presentCount
        }
        $lastBegin=$p.beginUs; $lastPresent=$p.presentUs
        if (($p.flags -band 2) -ne 0) { $redraws++ }
        if (($p.flags -band 4) -ne 0) { $repeats++ }
        if (($p.flags -band 7) -eq 1) { $frames.Add($p) }
    }
    $lastEvent=-1L; $activeVo=$false; $configured=$false
    foreach ($e in $HostRecord.events) {
        if (!(Test-EmbeddedInteger $e.us) -or $e.us -lt $lastEvent -or !$e.name) {
            $errors.Add('Invalid client event timestamp or name.')
            continue
        }
        $lastEvent=$e.us
        if ($e.name -ceq 'current-vo' -and $e.value -ceq 'libmpv') { $activeVo=$true }
        if ($e.name -ceq 'vo-configured' -and ($e.value -ceq 'yes' -or [object]::Equals($e.value,$true))) { $configured=$true }
        if ($e.name -ceq 'hwdec-current' -and $null -ne $e.value -and $e.value -is [string] -and $e.value.Length) {
            if (!$selected.Contains($e.value)) { $selected.Add($e.value) }
        }
    }

    $observed=if (!$selected.Count) {'unknown'} elseif ($selected.Count -gt 1) {'mixed'} else {$selected[0]}
    $selection=if ($observed -ceq 'unknown') {'BLOCKED'} elseif ($observed -ceq $HostRecord.mode) {'PASS'} else {'FAIL'}
    $deviceBound=$ExpectedLuid.Length -gt 0 -and $ExpectedLuid -ieq $HostRecord.adapterLuid -and
        [object]::Equals($HostRecord.hostTargetSameDevice,$true)
    $targetBound=(Test-EmbeddedInteger $HostRecord.hwnd) -and $HostRecord.hwnd -gt 0 -and
        (Test-EmbeddedInteger $HostRecord.swapChainHwnd) -and $HostRecord.hwnd -eq $HostRecord.swapChainHwnd -and
        (Test-EmbeddedInteger $HostRecord.renderContextRc) -and $HostRecord.renderContextRc -eq 0 -and
        $HostRecord.options.vo -ceq 'libmpv' -and $HostRecord.options.hwdec -ceq $HostRecord.mode -and
        $activeVo -and $configured
    $limitedSourceTarget=$HostRecord.target.format -ceq 'B8G8R8A8_UNORM' -and
        (Test-EmbeddedInteger $HostRecord.target.width) -and $HostRecord.target.width -eq 384 -and
        (Test-EmbeddedInteger $HostRecord.target.height) -and $HostRecord.target.height -eq 64
    $readbacksValid=(Test-EmbeddedInteger $HostRecord.hostReadbacks) -and $HostRecord.hostReadbacks -ge 0
    if (!$readbacksValid -or ($HostRecord.intent -cne 'pixels' -and $HostRecord.hostReadbacks -ne 0)) {
        $errors.Add('Missing or unexpected host staging readback.')
    }
    $submission=if ($errors.Count) {'FAIL'} elseif (!$frames.Count -or !$deviceBound -or !$targetBound) {'BLOCKED'} else {'PASS'}
    $coverage=if ($HostRecord.intent -ceq 'close') {
        if ($frames.Count -gt 0) {'PASS'} else {'BLOCKED'}
    } elseif ($HostRecord.intent -cin 'steady','pixels') {
        if ($frames.Count -eq 16) {'PASS'} else {'FAIL'}
    } else {'BLOCKED'}
    $released=(Test-EmbeddedInteger $HostRecord.teardownStartUs) -and (Test-EmbeddedInteger $HostRecord.teardownEndUs) -and
        $HostRecord.teardownStartUs -ge 0 -and $HostRecord.teardownEndUs -ge $HostRecord.teardownStartUs
    $termination=if ($HostRecord.status -ceq 'FAIL') {'FAIL'}
        elseif (!$released -or ![object]::Equals($HostRecord.fileLoaded,$true)) {'BLOCKED'}
        elseif ($HostRecord.intent -ceq 'close' -and $HostRecord.endReason -ceq 'window-close') {'PASS'}
        elseif ($HostRecord.intent -cne 'close' -and $HostRecord.endReason -ceq 'eof' -and
            (Test-EmbeddedInteger $HostRecord.endError) -and $HostRecord.endError -eq 0) {'PASS'} else {'FAIL'}
    $intervals=@(for($i=1;$i -lt $frames.Count;$i++){[long]$frames[$i].presentUs-[long]$frames[$i-1].presentUs})
    $pixelStatus='NOT_TESTED'; $ptsStatus='NOT_TESTED'; $score=$null; $ptsErrors=$null; $missingPts=0
    $timelineSource='not observed'
    if ($HostRecord.intent -ceq 'pixels') {
        if ($frames.Count -ne 16 -or !$readbacksValid -or $HostRecord.hostReadbacks -lt $frames.Count -or !$limitedSourceTarget) {
            $pixelStatus='FAIL'; $ptsStatus='BLOCKED'
        } else {
            $ptsErrors=0
            $points=[object[]]::new(16)
            for ($i=0;$i -lt 16;$i++) {
                $points[$i]=$frames[$i].rgbSamples
                $t=$null
                if ($frames[$i].PSObject.Properties['frozenPlaybackTime']) {
                    if ($HostRecord.options.audio -ceq 'no') { $t=$frames[$i].frozenPlaybackTime }
                    $timelineSource='time-pos on the frozen video-only frame before frame-step'
                } elseif ($frames[$i].PSObject.Properties['videoPts']) {
                    $t=$frames[$i].videoPts
                    $timelineSource='separate video-pts property query'
                }
                if (!(Test-EmbeddedInteger $frames[$i].ptsReplyRc) -or $frames[$i].ptsReplyRc -ne 0 -or
                    !(Test-EmbeddedInteger $frames[$i].ptsReplyUs) -or $frames[$i].ptsReplyUs -lt $frames[$i].presentUs -or
                    ($i+1 -lt $frames.Count -and $frames[$i].ptsReplyUs -gt $frames[$i+1].beginUs) -or
                    !(Test-EmbeddedNumber $t)) { $missingPts++; continue }
                if ([math]::Abs([decimal]$t*90000-$Reference.pts90k[$i]) -gt 1) { $ptsErrors++ }
            }
            $ptsStatus=if ($ptsErrors) {'FAIL'} elseif ($missingPts) {'BLOCKED'} else {'PASS'}
            try {
                $score=Measure-StockSdrSamples $points $Reference $Reference.pixelFormat
                $pixelStatus=$score.status
            } catch {
                $pixelStatus='FAIL'
                $errors.Add($_.Exception.Message)
            }
        }
    }
    $strictRequested=$HostRecord.mode -cne 'no' -and $HostRecord.options.'hwdec-software-fallback' -ceq 'no'
    $native=if ($HostRecord.mode -cnotin 'd3d11va','qsv','d3d12va') {'NOT_TESTED'}
        elseif ($selection -ceq 'FAIL' -or $HostRecord.status -ceq 'FAIL') {'FAIL'} else {'BLOCKED'}
    $bridge=$null
    if ($HostRecord.mode -ceq 'qsv' -and $HostRecord.options.'gpu-hwdec-interop' -ceq 'qsv-d3d11-m0' -and
        $strictRequested -and $selection -ceq 'PASS' -and $submission -ceq 'PASS') {
        $bridge=Measure-EmbeddedQsvLineage $HostRecord $Reference $Codec
        $native=$bridge.status
    }
    [pscustomobject]@{
        requested=$HostRecord.mode; intent=$HostRecord.intent; observed=$observed; activeDecoderObservations=$selected.ToArray()
        decoderSelection=$selection; strictHardwareRequested=$strictRequested; hostTargetDeviceBound=$deviceBound; hwndAndRenderContextBound=$targetBound
        sourceSizedBgraTarget=$limitedSourceTarget; renderAndPresent=$submission; sourceFrameCoverage=$coverage
        activeLibmpvVo=$activeVo; voConfigured=$configured; endAndTeardown=$termination
        presents=$presents.Count; newFrameSubmissions=$frames.Count; redraws=$redraws; repeats=$repeats
        sourceFramePresentIntervalsUs=$intervals; hostReadbacks=$HostRecord.hostReadbacks; nativeResourceLineage=$native
        bridge=$bridge; decoderToRendererTransfers=$(if($bridge -and $native -ceq 'PASS'){'one observed GPU VP blit per mapped frame'}else{'unknown'})
        driverInternalTransfers='unknown'; gpuExecution=$(if($bridge -and $native -ceq 'PASS'){'VP completion queries'}else{'not established by render/present return codes'})
        displayCadence='unknown'
        renderedSdrSamples=$pixelStatus; presentedFramePts=$ptsStatus; timelineObservation=$timelineSource; decoderPacketPts='unknown'
        ptsErrors=$ptsErrors; missingPts=$missingPts
        referenceScore=$score; evidenceErrors=$errors.ToArray()
    }
}
