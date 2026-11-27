# DF completion and acceptance

**Accepted:** 2026-11-27, following targeted re-audit, final corrections and
formatting reconciliation. This is the completed Domain Foundation baseline;
CAT-FACTORY-01 is the immediate follow-up and has not started.

## Delivered scope

DF delivered Document/Checkbox terminology, composed common Record properties and
Tags for Log/Document/TODO, explicit Root ownership, shared Composition rules,
passive cmark-backed semantic parsing, validated Ownership projections and bounded
structured diagnostics. Storage, Catalog, IPC and existing Frontend consumers were
adapted under the approved pre-v1.0 schema-version-1 policy, without Dataset migration.

Individual instructions and Composite Commands share immutable structured IR,
typed C++ Builders and a generic coroutine evaluator. Composite calls stay within
one Process. Resource Scopes use all-or-none Reservations with worker-free waits;
the temporary WriterPermit preserves serialized writes. Move, Save and Create use
this execution path alongside Access, Control and Maintenance. Revision validation,
accepted Session retention and ordered authoritative-effect evidence are preserved.

Mandatory resources and persistence preconditions are runtime-owned. Persistence
revalidates the actual candidate, target, exact Revision, authoritative owner and
dependencies under protection; no reusable authorization token is trusted.
Handler/contract access is restricted to checked execution. Trusted capturing C++
computations remain permitted with explicit typed inputs/outputs; this is not a
native-code sandbox. Unexpected implementation failures propagate fatally while
retaining known authoritative effects and persistence evidence.

Canonical detail: [D19–D21](../../architecture/decisions.md),
[Command System](../../architecture/command-system.md),
[implementation design](../plans/domain-foundation-design.md) and
[scope/remaining obligations](../plans/domain-foundation.md).
Production definitions are in
[record_processes.cpp](../../../server/src/operations/record_processes.cpp), with
[typed IR](../../../server/include/execution/command_ir.hpp) and
[checked evaluation](../../../server/include/execution/process.hpp).

## Review closure

| Finding | Accepted disposition |
| --- | --- |
| DF-AUD-001 | Runtime-derived resources; private handlers/contracts; supported authoring APIs cannot bypass checked execution |
| DF-AUD-002 | Unified structured IR and real composites; actual-candidate validation replaces constructible authorization |
| DF-AUD-003 | Coordination-side Edit Control remains responsive under Access saturation |
| DF-AUD-004 | Shared resolver and protected authoritative owner revalidation; unsupported ownership changes reject without writes |
| DF-AUD-005 | Source-safe structural diagnostics survive Catalog, Maintenance, Application and IPC; retention/wire limit 128 |
| DF-AUD-006 | Public Move/TODO-status APIs expose optional strict Revision checks |
| DF-AUD-007 | Duplicate Modified-context assignments removed |
| DF-AUD-008 | Deferred performance observation; no established regression or open correctness defect |
| DF-AUD-009 | Direct resource, step, depth and effect budget tests; malformed-reference, scope, frame and IR reuse tests added |
| DF-AUD-010 | Document sample terminology corrected |
| DF-AUD-011 | Active documentation reconciled; formal acceptance recorded |
| DF-COR-001 | Unexpected execution/codec exceptions escape operational-error translation and preserve fatal evidence |
| DF-COR-002 | Interpreter owns its program across coroutine suspension |
| DF-COR-003 | Resource-limit inspection no longer consumes the requirements it must enforce |

Direct persistence bypass, stale candidate/Revision, resolver-state, zero-write
rejection and exception-boundary tests exercise production instruction contracts.
The Session-retention, Load/Move/Load and partial-startup regressions pass.
Evidence remains in the
[Application tests](../../../tests/application), [Storage tests](../../../tests/storage)
and [Core tests](../../../tests/core), rather than superseded audit matrices.

## Final verification and limits

Native macOS arm64 Debug, CMake 4.5.0 and `/usr/bin/c++`: configure/build passed;
**624/624 regular tests**, **8/8 serial resource-limit tests**, and **44/44 targeted
C++ ASan/UBSan tests** passed after finalization formatting, with no sanitizer
diagnostics. Tests and Coverage Guards were not weakened. Regular/resource commands:

```sh
ctest --test-dir build -C Debug -LE resource_limits --parallel --output-on-failure --no-tests=error
ctest --test-dir build-resource-limits -C Debug -L resource_limits --parallel 1 --output-on-failure
```

The separate sanitizer build used `-fsanitize=address,undefined
-fno-omit-frame-pointer` for C++ and sanitizer linker flags. Its targeted selection:

```sh
env UBSAN_OPTIONS=halt_on_error=1 ASAN_OPTIONS=halt_on_error=1 ctest --test-dir build-df-sanitizer -C Debug -R 'CommandIrTest|ProcessRuntimeTest|CodecExceptionBoundaryTest|OwnershipTest|DirectPersistence|DirectCreate|ProtectedSave|ChangedCandidate|EncodingFailures|StructuralDiagnostics|KnownInvariantDefect|IpcDisconnectPreservesQueuedOwnerUpdateAndExcludesCompetingEditor|PartialStartupPreservesMarkerAndReleasesOwnership|LoadMoveLoadUsesFreshLocatorWithoutDiscoveryOrBusy' --parallel 2 --output-on-failure
```

Native IPC runs required local socket access outside the restricted sandbox.
Documentation and whitespace checks passed. Seven DF-attributable formatting
violations were corrected without behavior changes; seven unrelated pre-existing
files remain nonconforming with clang-format 23.1.5: `loading_status.hpp/.cpp`,
`state_preservation.hpp`, `drawer.cpp`, `configuration.cpp`, `backend_child.cpp`
and `column_layout_test.cpp`. Pre-DF comparison used
`7d406a595c4036168f0590334131cc631605005e`; today's formatter also flags two old
sites superseded by DF, distinct from their corrected new DF code.

Static analysis is uncertified: Homebrew clang-tidy 23.1.5 could not resolve
`std::jthread`/`std::stop_token` with configured Apple SDK headers; that run was
interrupted after compiler errors despite a passing native build. C dependencies
were not separately sanitizer-instrumented. Full sanitizer coverage, ThreadSanitizer,
Release, Linux/Windows runtime and actual power-loss verification are not claimed.
Neither bounded completion under arbitrary hangs nor external-writer filesystem
CAS is guaranteed.

## Deferred work

[DF-AUD-008](../plans/domain-foundation.md#deferred-performance-observation--df-aud-008)
tracks repeated reads, decoding, parsing/validation and scheduler scans. Comparative
measurement must justify optimization, preserving mandatory validation and resource
guarantees. No optimization Work Package is required by this observation.

Parallel writers, complete Owned Creation, compound Recovery and Semantic Editing
remain with their [existing Work Packages](../roadmap.md). CONS-03 remains the
general priority/fairness review; CAT-FACTORY-01 remains the unstarted next task.
The separate [PUSH-VERIFY-01](../plans/application.md#push-verify-01--shutdown-timing-investigation)
obligation remains conditional and is not closed by passing DF tests.
