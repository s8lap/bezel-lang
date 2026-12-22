#pragma once

// The AOT test oracle: compile a Bezel program to a native executable with the
// real driver and run it in a subprocess. This header is what a test needs to
// CALL the oracle; the implementation, and the reasons behind its isolation,
// caching and failure reporting, are in aot_support.cpp, which is compiled once
// and linked into every test binary.
//
// Nearly every test includes this header, so it must not reach a compiler
// header (src/sema, src/parser, src/ast, src/ownership, src/codegen): an edit
// there would recompile the whole suite. scripts/check_aot_support_includes.py
// enforces that. A test that uses the front-end API or the in-process JIT
// harness includes the header that declares it.
//
// RETURN TYPE: both return `JitResult` (the runJit struct), so every downstream
// `.ran` / `.exitCode` / `.diagnostics` call site is untouched (migration plan
// §2; WS6 §3). The added `JitResult::stdoutText` carries the captured program
// stdout — the value channel for observables that cannot fit an 8-bit exit code.
// On a compile/link REJECT (or compiler crash/timeout), the diagnostics carry
// one Error whose message is the captured driver stderr text (S1: no test
// inspects a JitResult diagnostic's .location; the stderr blob keeps
// .hasErrors() true and message.find(...) assertions matching).
//
// TWO SEMANTIC DIFFERENCES FROM runJit (documented, inherent — not bugs here):
//   1. runJit returns the raw 32-bit int from main(); a process exit status is
//      8-bit (WEXITSTATUS masks to 0..255). A test whose Main returns a value
//      outside 0..255 (256, 1559, -1, ...) does NOT round-trip through the exit
//      code and must move its observable to stdout (captured in stdoutText).
//   2. The AOT front-end is STRICTER: a program runJit accepts (it skips the
//      ownership / DA / static-init / §33.5 entry-point passes) may be REJECTED
//      here, surfacing as ran=false with the rejection in `diagnostics`.

#include <atomic>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "support/CodegenOptions.hpp"
#include "support/jit_result.hpp"

namespace bezel::test {

// ── checkedToolchainSkips + forceToolchainMissing (fix #3733) ─────────────
//
// WHY THIS PAIR EXISTS. `runAotCheckedImpl` probes `clang --version` once per
// process and, on failure, returns `ran=false` with a single
// `Severity::Error` carrying the literal message "<name>: SKIP — C toolchain
// (clang) unavailable for the ASan link" (the in-source comment at the
// chokepoint names this). 2,046 call sites in 634 files reach that branch
// (measured 2026-09-17 at b57a712e) and the absorption surface is the ~1,518
// `wasSkipped`/`SKIP (not a failure)` lines — #3733 is the whole program of
// ratcheting + burn-down for this silent-skip class.
//
// THE LOUD HALF (this pair + the per-process line in test_main.cpp + the shard
// JSON field + the run_parallel.sh floor) is the harness side: a box without
// clang fails the run loudly instead of silently reporting clean PASS having
// run no sanitizer at all. The source half (`scripts/check_toolchain_skip_surface.py`)
// freezes the 2,046-call-site surface so it cannot grow while the burn-down
// runs. Both halves are wired into the same gate cycle (spec §1 / issue #3733).
//
// `forceToolchainMissing()` is the test-only knob that forces the SKIP path
// unconditionally regardless of whether the box has clang — mirrors the
// `forceSanitizeAddress()` shape (`tests/support/force_sanitize.hpp`). It is
// NOT memoized because the regression test sets it at runtime via setenv(),
// so it must be re-read on every call (cheap, one getenv). Production paths
// never set it, so the cost is irrelevant.
bool forceToolchainMissing();

// Process-wide counter for every `runAotChecked` row that hit the toolchain
// SKIP branch. Modelled on `nativeSanitizerUnavailableSkips()`
// (tests/native_test_harness.hpp:65–68). Atomic, memoised; incremented at the
// ONE chokepoint inside runAotCheckedImpl (the early-return at the probe).
// tests/test_main.cpp reads this once per process and prints it
// UNCONDITIONALLY (so "0" is a positive confirmation the oracle ran), and
// the additive `checked_toolchain_skips` field in the shard JSON carries it
// to tests/run_parallel.sh's sum + floor.
std::atomic<std::size_t>& checkedToolchainSkips();

namespace aot_detail {

// True if `text` carries an ASan / LSan report headline — the runAotChecked
// "sanitizer fired" signal (qr1 M3: the UNAMBIGUOUS signal, independent of any
// exit-code sentinel a program might legitimately return). With
// abort_on_error=0 the sanitizer always PRINTS one of these before exiting, so
// the presence of a report — not the bare exit code — is the reliable oracle.
bool hasSanitizerReport(const std::string& text);

// Pull "<bytes> byte(s) leaked in <allocations> allocation(s)" out of LSan's
// SUMMARY line so the census records NUMBERS, not just "leaked". Returns false
// (leaving the outputs untouched) when the line is absent or malformed — the
// caller then reports the leak without a size rather than inventing one.
bool parseLeakSummary(const std::string& text, unsigned long long& bytes,
                      unsigned long long& allocs);

}  // namespace aot_detail

// ---------------------------------------------------------------------------
// runAot — compile `source` to a native executable via the REAL driver
// (Driver::compileFile, forked for crash/hang isolation) and run it, capturing
// {ran, exitCode, stdout, diags}.
//
//   ran      : true iff it compiled, linked, and ran to normal termination.
//   exitCode : the process exit status (8-bit) when ran==true; -1 on a crash /
//              timeout (mirrors runJit's failWith).
//   stdoutText: the program's captured stdout (bounded to 256 KiB).
//   diagnostics: on a compile/link reject OR a compiler crash/timeout, one Error
//              diagnostic carrying the driver stderr (so `.hasErrors()` is true
//              and downstream wrappers that inspect diagnostics behave as under
//              runJit). A compiler crash is isolated (ran=false), never fatal.
// ---------------------------------------------------------------------------
JitResult runAot(std::string_view source,
                 const codegen::CodegenOptions& optsIn);

// Convenience: default (release) codegen options — full parity with runJit.
//
// §22.16 / issue #4386: defaults `checkedContracts = true` to preserve the
// pre-#4386 always-on behavior for the contract test corpus. The pre-#4386
// codegen emitted `ensures`/`invariant` evaluations unconditionally, so the
// existing contract tests assume a violated clause raises
// ContractViolationException under `runAot(source)`. Without this default
// those tests would break the moment the production default flipped to the
// §22.16 release default (clauses not emitted). Tests that want the §22.16
// release default pass `CodegenOptions{}` explicitly to the two-arg form.
JitResult runAot(std::string_view source);

// ---------------------------------------------------------------------------
// runAotCheckedDisposal — the AOT counterpart of the JIT harness's
// runJitChecked (support/codegen_support.hpp). This is checked-disposal MODE
// (§28.2 v0.134 / issue #601), NOT the ASan/LSan memory net that runAotChecked
// provides — the two "checked" helpers are ORTHOGONAL and must not be confused:
//
//   * runAotChecked  -> opts.sanitizeAddress = true : instruments the GENERATED
//     code with AddressSanitizer and links -fsanitize=address, catching
//     use-after-free / out-of-bounds READs and leaks in emitted loads (WS2).
//   * runAotCheckedDisposal (here) -> opts.checkedDisposal = true : §28.2's
//     LANGUAGE-LEVEL rule that any instance-member access on a logically-
//     disposed instance raises DisposedAccessException (§31.4). Instance-method
//     entries and property/indexer/field accessors emit a disposed-flag guard,
//     and the heap free is quarantined so the flag check after disposal is
//     well-defined. This is exactly `bezelc --checked-disposal` (main.cpp) and
//     mirrors runJitChecked, which sets the identical bit (opts.checkedDisposal
//     = true) before running.
//
// It drives the SAME forked Driver::compileFile + subprocess-run path as runAot
// (via the runAot(source, opts) overload) — the shipping AOT oracle, stricter
// than the JIT harness — differing from plain runAot by exactly one bit,
// opts.checkedDisposal. A program that uses a disposed instance therefore raises
// DisposedAccessException (which a `catch DisposedAccessException` arm can
// observe, e.g. returning 1) here, whereas under plain runAot no guard is
// emitted and the access is undefined behaviour. The return type is JitResult,
// so `.ran` / `.exitCode` / `.diagnostics` call sites are untouched.
JitResult runAotCheckedDisposal(std::string_view source);

// ---------------------------------------------------------------------------
// runAotCheckedContracts — the AOT counterpart of `--checked-contracts`
// (issue #4386 / §22.16, parallel to runAotCheckedDisposal above). When
// checked-contracts MODE is on, `ensures` clauses evaluate at every normal-
// completion path and `invariant` clauses evaluate at every construction-exit
// / public-method-entry / public-method-exit point; a false clause raises
// ContractViolationException. This is exactly what `bezelc --checked-contracts`
// (main.cpp) sets (opts.checkedContracts = true) and matches the pre-#4386
// always-on behavior. The unchecked counterpart is
// `runAot(program, codegen::CodegenOptions{})` (the two-arg form with the
// production default — opts.checkedContracts defaults to false) so a test
// can directly assert that the §22.16 release default is "clauses are not
// emitted at codegen". Orthogonal to `runAotCheckedDisposal` — the two modes
// are independent per-build choices and can be combined by passing both bits
// in `CodegenOptions`.
//
// Drives the SAME forked Driver::compileFile + subprocess-run path as runAot
// (via the runAot(source, opts) overload) — the shipping AOT oracle —
// differing from plain runAot by exactly one bit, opts.checkedContracts. A
// program whose checked clauses fault therefore raises
// ContractViolationException (which a `catch ContractViolationException` arm
// can observe, e.g. returning 1) here, whereas under plain runAot the
// clauses are skipped and the fault is unobservable. The return type is
// JitResult, so `.ran` / `.exitCode` / `.diagnostics` call sites are
// untouched.
JitResult runAotCheckedContracts(std::string_view source);

// ---------------------------------------------------------------------------
// runAotOut — the VALUE CHANNEL for observables that do not fit an 8-bit exit
// code. A process exit status is masked to 0..255 (WEXITSTATUS), so a program
// whose Main returns a value outside that range — a negative (IndexOf-not-found
// = -1, a negative mod result), or a large one (1000, 2024, 60007) — cannot
// round-trip through `runAot(...).exitCode` the way it did through the in-process
// JIT's raw 32-bit int (see this header's "TWO SEMANTIC DIFFERENCES", #1).
//
// The mechanical migration of such a test is: make the program PRINT its result
// with `Console.WriteLine(<expr>)` (stdlib §2.1 — real API, per-type numeric
// overloads since v0.165) and `return 0`, then assert on the captured stdout
// instead of the exit code. runAotOut is the one-call counterpart to that: it
// returns the program's stdout with a SINGLE trailing line-ending stripped, so
// the expected string is the bare "<value>" (NOT "<value>\n"). Console.WriteLine
// appends Console.NewLine — "\n" on Unix, "\r\n" on Windows — so baking the
// terminator into the expected string would be platform-dependent; stripping it
// here keeps every migrated test's expectation platform-independent. Returns the
// sentinel "<did-not-run>" if the program was rejected / crashed / timed out —
// mirroring the `run()` helpers' `r.ran ? … : -999` idiom on the string channel.
// A test that prints MULTIPLE lines (or needs the raw bytes) should use
// runAot(...).stdoutText directly rather than this single-value helper.
std::string runAotOut(std::string_view source);

// ---------------------------------------------------------------------------
// runAotChecked — the per-program AddressSanitizer/LeakSanitizer memory net
// (migration plan §2 memory tier; WS2). The SAME forked Driver::compileFile as
// runAot but with `opts.sanitizeAddress = true`, so the GENERATED Bezel code is
// ASan-instrumented (qr1 S3: use-after-free / out-of-bounds READs in emitted
// loads are caught at the access, not merely the allocator-level leaks/double-
// frees the runtime interceptors net) and the executable is linked against the
// ASan runtime, then run under LeakSanitizer. A sanitizer error at exit (leak,
// double-free, use-after-free) FAILS: it surfaces as ran=false with the report
// in `diagnostics`, so a wrapper doing `r.ran ? r.exitCode : -999` flips to the
// failure sentinel. A clean program returns normally (ran=true, exitCode=
// program's, LSan-clean).
//
// qr1 S2: one pipeline with runAot (same forkedCompile, same §33.5 entry-point
// check) — they can't drift. qr1 M3: a real sanitizer failure is detected by the
// ASan/LSan REPORT TEXT, never a bare exit code, so a program legitimately
// returning 99 from Main is NOT misread as a sanitizer failure.
//
// SKIP semantics: if the toolchain cannot build an ASan executable, returns
// ran=false with a diagnostic beginning "runAotChecked: SKIP" so a caller can
// distinguish "environment can't run this" from "the program is dirty".
// ---------------------------------------------------------------------------
JitResult runAotCheckedImpl(std::string_view source,
                             const char* name,
                             bool detectLeaks,
                             codegen::CodegenOptions opts = {});

JitResult runAotChecked(std::string_view source);

// runAotChecked with extra front-end/codegen options (the ASan/LSan bit is
// still this harness's own). Used by tests that must exercise a non-default
// compiler mode under the memory net - e.g. the proposal 0082 stage-1
// prototype flag (#3048), whose whole subject is disposal timing.
JitResult runAotChecked(std::string_view source,
                        const codegen::CodegenOptions& opts);

// runAotCheckedLenient — issue #2214. Like runAotChecked but with
// LeakSanitizer DISABLED at runtime (detect_leaks=0); the generated-code
// AddressSanitizer (use-after-free / out-of-bounds in emitted loads) is still
// active. Use this for tests whose program intentionally or incidentally leaks
// (e.g. exercising for-in over an IOwningEnumerable<Drain>, where the for-in
// enumerator's own lifecycle is what's being tested and a leak in the test
// scaffold would otherwise trip the leak sentinel before the iteration count
// can be observed). The test program is NOT verified leak-clean under this
// helper — use runAotChecked for the ASan/LSan memory net. Crash and
// generated-code-ASan detection are unchanged: a real sanitizer error or a
// process crash still surfaces as ran=false with the report in `diagnostics`.
JitResult runAotCheckedLenient(std::string_view source);

struct ModuleSource {
    std::string name;      // the Bezel module name (§2.1); may be DOTTED
    std::string source;    // its full compilation-unit text
};

// Shared implementation of the two multi-module oracles. `asanOptionsOverride`
// is the runAotChecked family's `detect_leaks=<0|1>:exitcode=99:abort_on_error=0`;
// empty selects runAot's own (#1822 / #4638) environment.
JitResult runAotModulesImpl(const std::vector<ModuleSource>& modules,
                            std::string_view entry, const char* name,
                            codegen::CodegenOptions opts,
                            const std::string& asanOptionsOverride);

// runAot for a program with imports. Same oracle as runAot: same forced-ASan
// sweep, same #4638 leak-oracle handling, same {ran, exitCode, stdoutText,
// diagnostics} contract. Modules may be supplied in ANY order — the build
// order is derived from their `import` declarations.
JitResult runAotModules(const std::vector<ModuleSource>& modules,
                        std::string_view entry,
                        const codegen::CodegenOptions& opts = {});

// runAotChecked for a program with imports: generated-code ASan plus
// LeakSanitizer, `detect_leaks=1:exitcode=99:abort_on_error=0` — the same
// environment and the same report-text oracle `runAotChecked` uses, so a leak
// in a two-module program is detected exactly as it is in a one-module one.
//
// The toolchain probe and the SKIP accounting are `runAotCheckedImpl`'s, and
// are replicated here rather than factored out of it because the two differ
// in what they compile (one source vs a set) and that difference runs through
// the whole body. A skip here counts into the SAME `checkedToolchainSkips()`
// denominator, which is what `check_toolchain_skip_surface` measures.
JitResult runAotModulesChecked(std::vector<ModuleSource> modules,
                               std::string_view entry,
                               codegen::CodegenOptions opts = {});

}  // namespace bezel::test
