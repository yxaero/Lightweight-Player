# HW-AC-01 — Query D3D11 decoder profiles on an identified adapter

| Issue | Requirements | Layer | Initial status |
|---|---|---|---|
| HW-002a | DEC-01 discovery subset. Supplies capability evidence for the future META-01 inspector. | L2 for integration and failure handling. L3 for physical adapter capabilities. | NOT_TESTED |

Independent reviewer: Codex, 2026-11-25. Contract verdict: **APPROVE** for the C++20/CMake DXGI and D3D11 capability probe. HW-001 supplies identified inputs, machine metadata and synthetic controls. Any private owner data and pending approvals retain their existing status. Decoder initialization, actual output-surface negotiation and frame validation require later issues.

## Setup and oracle

Use an identified build of the documented native entry point. Record compiler, SDK, binary digest, machine alias, OS build, driver, run time, requested adapter and input width/height. Use known dimensions from the HW-001 synthetic controls for L2. On the physical target, the owner uses actual sample dimensions from the private inventory. Keep all real source evidence and per-device raw logs private.

For L3, collect independent observations on the same adapter, boot, desktop session, topology and driver. Use a second trusted capability tool with equivalent queries, or inspect the SDK call inputs and returned values in a debugger before formatting the application report. Capture reference adapter LUIDs, adapter-to-output relationships, runtime profile count/GUIDs, format flags and configuration counts/fields for representative supported and unsupported results when exposed. The probe's formatted JSON alone is insufficient as its own oracle. An unavailable oracle leaves those comparisons unverified. For L2, deterministic API-result tests can check serialization and error handling alongside a real process invocation. WARP cannot supply a physical-adapter verdict.

## HW-002a-ADAPTER — Identity and outputs

- List all adapters the runtime enumerates, including software entries when exposed, with distinct LUIDs and the reported vendor/device IDs and software flag. Preserve identity if display names repeat. Enumerate each adapter's outputs, retaining their indices, available attachment state and enough information to distinguish routes within the private report. A genuine zero-output adapter remains identifiable. Record enumeration errors separately from normal exhaustion.
- Request a particular hardware adapter using the documented selection mechanism. Verify that the device actually used for the video queries belongs to its LUID. Select a second adapter if available. A missing requested adapter or rejected hardware device must yield an identifiable unsuccessful result. Do not silently move the query to another adapter or WARP.

## HW-002a-QUERY — Complete, attributable capability results

1. Compare the runtime profile count to the report. Every index must have its exact returned GUID or a recorded failure for that index. Preserve unrecognized GUIDs as values. A friendly codec name needs an authoritative GUID mapping. A private or unrecognized GUID supplies no additional codec or bit-depth claim.
2. For every returned profile, check NV12, P010, YUY2, Y210 and Y216. Record any additional formats the probe examines. Compare each format's actual HRESULT and, on success, its returned support flag. A successful call with a false flag, a failed call and an unattempted check must remain distinguishable. Use the same adapter for each row.
3. For supported format/profile pairs, query configuration counts at the requested sample width and height. Retain the exact descriptor, HRESULT and count, including a successful zero count. Retrieve each reported configuration or record its individual failure. Preserve its index and fields sufficient to compare configurations, including bitstream mode, minimum render targets and decoder-specific value. Compare a returned configuration's fields directly with the oracle. Unsupported and failed format checks must not acquire successful configurations.
4. Require exact equality for IDs, dimensions, HRESULT values, flags, counts, indices and checked configuration fields. Hexadecimal spellings, GUID letter case and row order may differ if identity is preserved. Retain the link to the applicable private sample or synthetic run. D3D11's basic decoder descriptor takes profile GUID, width, height and output format. A source's cadence or bitstream classification is context, not a tested API parameter. [D3D11 video device](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nn-d3d11-id3d11videodevice) · [Decoder descriptor](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ns-d3d11-d3d11_video_decoder_desc) · [Decoder configuration](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ns-d3d11-d3d11_video_decoder_config)

## HW-002a-FAILURE — Incomplete evidence and cleanup

Exercise invalid dimensions or malformed selection, an absent adapter and an unsupported format path. Cover a query failure and an unrecognized GUID through a controlled L2 fixture if the runner does not expose one naturally. The real CLI must reject malformed input and retain relevant failing API results, independent of any test-only input. Failed or partial enumeration has an explicit status or diagnostic. Device or output errors must terminate or advance deterministically. No unbounded enumeration retries. Repeated runs preserve completed evidence. Use the applicable G0/G1 checks and record debug-layer/live-object results or the named missing dependency.

A successful capability query establishes the observed API result for that tuple. Reports must leave decoder initialization, actual negotiated surface, hardware decoding, presentation, transfers, fidelity and power unmeasured. The broader HW-AC-01 negotiation requirement remains open until a later probe supplies actual evidence.

## Record results

Record each case, build, machine, layer, oracle and observed result. A mismatch against the independent observation is `FAIL`. A named missing prerequisite is `BLOCKED`, an attempted runner lacking the required physical capability is `SKIPPED`, and an unrun case is `NOT_TESTED`. A `PASS` for truthful failure handling is scoped to that behavior. Owner L3 sign-off and approval of any sanitized disclosure remain separate. Actual runs and evidence are pending.
