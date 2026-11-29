// fix #9821 (§9.7 *Records and disposal* / §28.9 *Runtime-managed types*,
// v0.360): a DECLARED record constructor whose body stores its by-value
// `string` parameter (`S := s`) left the constructed record naming the
// caller's string, which the caller then released (heap-use-after-free).
//
// THE DEFECT (MEASURED on r30-c1, 200 iterations, `bezelc --sanitize=address`:
// every UAF row below aborts with "heap-use-after-free"). §9.7: "Reference-
// typed fields in records are always borrows" — a record constructor's field
// store is a bare store, exactly the synthesized positional constructor's
// (#4254). But the string walk read a plain parameter of a resolved
// constructor as a call-bounded borrow (#2023), which is right for a CLASS
// constructor (its string-field store retains) and wrong for a RECORD one. So
// a caller-side local passed to `new RD(t)` kept its scope-end release armed
// while the record still named it, and the callee-side parameter retain
// (#9771) was wired for the synthesized constructor only.
//
// THE FIX. A declared record constructor that keeps a `string` parameter raw
// (stores it — bare, through `!`, or through a local copy — into a non-local
// target, or hands it to a `this(...)` chain; an imported one,
// whose body is not visible, is assumed to) is treated as the positional
// constructor's raw store on every path: the string walk reads the position
// as an escape unless the #5855 map proves the record local call-bounded, and
// the #9771 callee retain marks a parameter argument there.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output. Overwriting a record
// property never releases the old record's strings (the pre-existing
// record-property-store leak family, which the positional twin shares), so
// the UAF rows do not pin leaks; the two controls run under `runAotChecked`
// (LeakSanitizer ON) and pin that a record which never leaves the frame
// keeps its source's release (no leak, no free).

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// fix-forward FF1: at most `maxAllocs` leaked allocations. The Trim rows
// below overwrite a record property, which never releases the old record's
// string (the pre-existing record-property-store leak family: r30-c1 leaks
// exactly 400 allocations on both rows), so they pin a CEILING at that
// count; the defect FF1 fixes doubled it (800 / 798). LeakSanitizer's exit
// status replaces the program's, so the stdout is pinned and the run must not
// trip ASan (no use-after-free, no over-release).
void leaksAtMost(const JitResult& r, const std::string& out,
                 unsigned long long maxAllocs) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    std::cout << "    [ LEAK COUNT ] " << leakedAllocations
              << " allocation(s) leaked (ceiling " << maxAllocs << ")\n";
    BEZEL_EXPECT_TRUE(leakedAllocations <= maxAllocs);
}

// The two-module twin of `runAotCheckedLenient`: generated-code ASan on,
// LeakSanitizer off. aot_support.hpp deliberately ships no shared helper for
// this until a row needs one ("this is three lines: it is the same
// `runAotModulesImpl` call with `detect_leaks=0:...`"); the imported-record
// row below needs it for the same reason the one-module UAF rows use
// `runAotCheckedLenient` (the overwritten record property's string is the
// pre-existing record-property-store leak, not this defect).
JitResult runModulesLenient(const std::vector<ModuleSource>& modules,
                            std::string_view entry) {
    bezel::codegen::CodegenOptions opts;
    opts.checkedContracts = true;
    opts.sanitizeAddress = true;
    return bezel::test::runAotModulesImpl(
        modules, entry, "runAotModulesCheckedLenient", opts,
        "detect_leaks=0:exitcode=99:abort_on_error=0");
}

const char* const kRecord =
    "public record RD "
    "  public readonly property S: string; "
    "  public constructor(s: string)  S := s;  end constructor; "
    "end RD; ";

// `K` is a heap holder that outlives every pass; `types` declares the record
// (`RD`, with `KeepD` its holder property and `init` its initializer),
// `statics` the callee, `body` runs once per pass of a 200-pass loop with `i`
// the pass, and `tail` prints what the holder kept after the loop (a freed
// string reads as an ASan report).
std::string withSink(const std::string& types, const std::string& init,
                     const std::string& statics, const std::string& body,
                     const std::string& tail) {
    return std::string("module M; import System; ") + types +
           "public class Sink  public property KeepD: RD := " + init +
           ";  end Sink; "
           "public class Program "
           "  public static readonly K: Sink := new Sink(); " +
           statics +
           "  public static method Main() "
           "    var i := 0; "
           "    while i < 200 do " + body +
           "      i := i + 1; "
           "    end; " + tail +
           "  end Main; "
           "end Program;";
}

}  // namespace

// Row 1 — THE ISSUE'S REPRO: the callee stores its by-value parameter through
// the declared constructor; the caller frees the fresh temporary after `Put`.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           issue_repro_param_stored_by_declared_record_ctor_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        kRecord, "new RD(\"\")",
        "public static method Put(s: string) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 2 — THE ISSUE'S CALLER-LOCAL TWIN: a string local handed to the
// declared constructor and stored in the holder; the local's scope-end
// release freed the string the record still named.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           issue_repro_caller_local_stored_by_declared_record_ctor_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        kRecord, "new RD(\"\")", "",
        "      var t := \"p\" + i.ToString(); K.KeepD := new RD(t); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 3 — the constructor body copies the parameter into a local first
// (`var x := s; S := x;`): the same raw store.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ctor_body_local_copy_of_param_stored_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public record RD "
        "  public readonly property S: string; "
        "  public constructor(s: string)  var x := s; S := x;  end constructor; "
        "end RD; ",
        "new RD(\"\")",
        "public static method Put(s: string) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 4 — a `this.`-qualified store next to a scalar field, two parameters:
// only the `string` position is the raw store.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ctor_body_this_qualified_store_beside_scalar_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public record RD "
        "  public readonly property S: string; "
        "  public readonly property N: int; "
        "  public constructor(s: string, n: int)  this.S := s; this.N := n; "
        "  end constructor; "
        "end RD; ",
        "new RD(\"\", 0)",
        "public static method Put(s: string) K.KeepD := new RD(s, 3); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length + K.KeepD.N); "));
    didNotCrash(r, 0, "7\n");
}

// Row 5 — the constructor the call resolves to hands the parameter on to a
// chained `this(...)` constructor that stores it (§22.10); both the callee
// parameter and the caller-local spelling.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           chained_this_ctor_stores_param_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public record RD "
        "  public readonly property S: string; "
        "  public readonly property N: int; "
        "  public constructor(s: string, n: int)  S := s; N := n; "
        "  end constructor; "
        "  public constructor(s: string)  this(s, 1);  end constructor; "
        "end RD; ",
        "new RD(\"\")",
        "public static method Put(s: string) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); "
        "      var t := \"q\" + i.ToString(); K.KeepD := new RD(t); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 6 — a `string?` parameter stored through `!` (`S := s!`, §7.8): the
// unwrap yields the same pointer, stored raw. (`S := s ?? "none"` is NOT this
// shape: `??` lowers to an owned result that retains, and is clean on r30-c1.)
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           nullable_param_unwrapped_store_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public record RD "
        "  public readonly property S: string; "
        "  public constructor(s: string?)  S := s!;  end constructor; "
        "end RD; ",
        "new RD(\"\")",
        "public static method Put(s: string?) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 7 — a CLASS constructor stores the record built from its parameter in
// its own field (`_d := new RD(s)`); the caller frees the temporary after
// `new Holder(...)` and `Len()` reads the freed string.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           class_ctor_field_holds_declared_record_of_param_spec_28_9) {
    auto r = runAotCheckedLenient(
        std::string("module M; import System; ") + kRecord +
        "public class Holder "
        "  private _d: RD; "
        "  public constructor(s: string) _d := new RD(s); end constructor; "
        "  public method Len(): int => _d.S.Length; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; var n := 0; "
        "    while i < 200 do "
        "      var h := new Holder(\"p\" + i.ToString()); "
        "      n := n + h.Len(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(n); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
}

// Row 8 — the record is IMPORTED: its constructor's body is not visible to
// the importer, so the store is assumed raw (the leak direction). Both the
// callee-parameter and the caller-local spelling.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           imported_declared_record_ctor_module_row_spec_9_7) {
    const std::string lib = std::string("module Lib; import System; ") + kRecord;
    const std::string app =
        "module App; import System; import Lib; "
        "public class Sink  public property KeepD: RD := new RD(\"\");  end Sink; "
        "public class Program "
        "  public static readonly K: Sink := new Sink(); "
        "  public static method Put(s: string) K.KeepD := new RD(s); end Put; "
        "  public static method Main() "
        "    var i := 0; "
        "    while i < 200 do Put(\"p\" + i.ToString()); i := i + 1; end; "
        "    var j := 0; "
        "    while j < 200 do "
        "      var t := \"q\" + j.ToString(); K.KeepD := new RD(t); j := j + 1; "
        "    end; "
        "    Console.WriteLine(K.KeepD.S.Length); "
        "  end Main; "
        "end Program;";
    auto r = runModulesLenient({ModuleSource{"Lib", lib}, ModuleSource{"App", app}},
                               "App");
    didNotCrash(r, 0, "4\n");
}

// CONTROL 1 — a record built from a caller-side string LOCAL that never
// leaves the frame still only borrows it: the #5855 map keeps the local's
// release armed (no leak), and the record is gone before it (no free).
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           control_local_only_record_of_local_borrows_spec_9_7) {
    auto r = runAotChecked(
        std::string("module M; import System; ") + kRecord +
        "public class Program "
        "  public static method Main() "
        "    var i := 0; var n := 0; "
        "    while i < 200 do "
        "      var t := \"p\" + i.ToString(); "
        "      var r := new RD(t); "
        "      n := n + r.S.Length; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(n); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

// CONTROL 2 — a local-only record built from the callee's PARAMETER is not
// retained (the #9771 rule: a call-bounded local only borrows).
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           control_local_only_record_of_param_borrows_spec_28_9) {
    auto r = runAotChecked(
        std::string("module M; import System; ") + kRecord +
        "public class Program "
        "  public static method Use(s: string): int "
        "    var r := new RD(s); "
        "    return r.S.Length; "
        "  end Use; "
        "  public static method Main() "
        "    var i := 0; var n := 0; "
        "    while i < 200 do n := n + Use(\"p\" + i.ToString()); i := i + 1; end; "
        "    Console.WriteLine(n); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

// FF1 rows (review r43-rev-c291-9821, probes a07 / a07b / a13 / a14): a
// constructor that REASSIGNS its parameter before the store stores the new
// value, not the caller's string, so the position is not a raw store. Before
// FF1 the scan kept reading `s` as the caller's string after the
// reassignment: the caller's string escaped (caller-local spelling) or was
// retained by the callee (parameter spelling) and nothing released it. LSan
// ON (`runAotChecked`).

const char* const kRecordReassignedLiteral =
    "public record RD "
    "  public readonly property S: string; "
    "  public constructor(s: string)  s := \"lit\"; S := s;  end constructor; "
    "end RD; ";

const char* const kRecordTrimIdiom =
    "public record RD "
    "  public readonly property S: string; "
    "  public constructor(s: string)  s := s.Trim(); S := s;  end constructor; "
    "end RD; ";

// Row FF1-1 — probe a07b: callee parameter, the constructor reassigns it to a
// literal. r30-c1 is clean (the record holds the literal); before FF1 it
// leaked 400 allocations.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ff1_param_reassigned_to_literal_before_store_no_leak_spec_9_7) {
    auto r = runAotChecked(withSink(
        kRecordReassignedLiteral, "new RD(\"\")",
        "public static method Put(s: string) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// Row FF1-2 — probe a07: the caller-local spelling of FF1-1 (leaked 398).
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ff1_caller_local_param_reassigned_to_literal_no_leak_spec_28_9) {
    auto r = runAotChecked(withSink(
        kRecordReassignedLiteral, "new RD(\"\")", "",
        "      var t := \"q\" + i.ToString(); K.KeepD := new RD(t); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// Row FF1-3 — probe a14: the normalisation idiom `s := s.Trim(); S := s;`
// with the callee parameter: 400 leaked allocations on r30-c1 (the record-
// property-store family), 800 before FF1.
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ff1_param_trim_idiom_does_not_leak_the_callers_string_spec_9_7) {
    auto r = runAotChecked(withSink(
        kRecordTrimIdiom, "new RD(\"\")",
        "public static method Put(s: string) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    leaksAtMost(r, "4\n", 400ull);
}

// Row FF1-4 — probe a13: the caller-local spelling of FF1-3 (798 before FF1).
BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ff1_caller_local_trim_idiom_does_not_leak_the_local_spec_28_9) {
    auto r = runAotChecked(withSink(
        kRecordTrimIdiom, "new RD(\"\")", "",
        "      var t := \"q\" + i.ToString(); K.KeepD := new RD(t); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    leaksAtMost(r, "4\n", 400ull);
}

// FF1 rows 5-6 — an alias LOCAL of the parameter reassigned before the store
// (`var x := s; x := "lit"; S := x;`). FF1 ends only the PARAMETER: on r30-c1
// this shape is `bezel: fatal: refcount over-release (string)` (the
// reassignment releases the caller's string the local only borrowed), and the
// reference the #9821 answer arms pays for that release. MEASURED: a variant
// of FF1 that also ended alias locals brought the fatal over-release back.
// Red on r30-c1, green with #9821 and with FF1.
const char* const kRecordAliasLocalReassigned =
    "public record RD "
    "  public readonly property S: string; "
    "  public constructor(s: string)  var x := s; x := \"lit\"; S := x; "
    "  end constructor; "
    "end RD; ";

BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ff1_param_alias_local_reassigned_before_store_spec_9_7) {
    auto r = runAotChecked(withSink(
        kRecordAliasLocalReassigned, "new RD(\"\")",
        "public static method Put(s: string) K.KeepD := new RD(s); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

BEZEL_TEST(declared_record_ctor_string_param_store_9821,
           ff1_caller_local_alias_local_reassigned_before_store_spec_28_9) {
    auto r = runAotChecked(withSink(
        kRecordAliasLocalReassigned, "new RD(\"\")", "",
        "      var t := \"q\" + i.ToString(); K.KeepD := new RD(t); ",
        "Console.WriteLine(K.KeepD.S.Length); "));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}
