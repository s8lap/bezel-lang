// fix #9823 (§35.3 *Construction and payload ownership* / §28.9
// *Runtime-managed types* / §35.4, v0.360): a callee that stores its by-value
// `string` PARAMETER into a §35.3 choice case construction held by a target
// the #6170 owner machinery does not own (another object's property or
// public field) left the stored value naming the caller's string, which the
// caller then released (heap-use-after-free).
//
// THE DEFECT (MEASURED on r30-c1, 200 iterations, `bezelc --sanitize=address`:
// every UAF row below aborts with "heap-use-after-free"). A by-value `string`
// parameter is an unowned borrow of the caller's ONE reference (§28.1). The
// §35.3 construction stores the payload with no retain. Only two kinds of
// holder give the constructed value a reference of its own: an #6170
// value-like choice OWNER field (`retainValueLikeChoiceValue`) and an armed
// owner local (the construction-site borrow-arg retain). So
// `K.KeepS := Shape.Named(s)` kept a pointer the caller freed right after
// `Put(...)` returned.
//
// THE FIX. The parameter is retained where it is lowered (the #9771 hook)
// when the construction is stored, directly or through an unarmed local, into
// a target that is not an #6170 owner. Every #6170 owner site is left alone,
// because a second retain there double-counts. The two controls pin that:
// the owner field stays exactly-once, and a local-only choice keeps only
// borrowing.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output. A non-owner holder never
// releases the old value's strings on overwrite, which is the leak direction
// the records share, so the UAF rows do not pin leaks. The controls run under
// `runAotChecked` (LeakSanitizer ON).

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

// The two-module twin of `runAotCheckedLenient` (see the note at the end of
// tests/support/aot_support.hpp: "this is three lines").
JitResult runModulesLenient(const std::vector<ModuleSource>& modules,
                            std::string_view entry) {
    bezel::codegen::CodegenOptions opts;
    opts.checkedContracts = true;
    opts.sanitizeAddress = true;
    return bezel::test::runAotModulesImpl(
        modules, entry, "runAotModulesCheckedLenient", opts,
        "detect_leaks=0:exitcode=99:abort_on_error=0");
}

const char* const kShape =
    "public choice Shape Circle(r: int), Named(n: string); end Shape; ";

// `K` is a heap holder that outlives every pass. `statics` declares the
// callee; `Put("p" + i.ToString())` runs once per pass of a 200-pass loop;
// the tail prints the length the holder's `Named` payload kept (a freed
// string reads as an ASan report). `hold` is the holder's member (named
// `KeepS`), `put` the callee's body.
std::string withSink(const std::string& hold, const std::string& put) {
    return std::string("module M; import System; ") + kShape +
           "public class Sink  " + hold + "  end Sink; "
           "public class Program "
           "  public static readonly K: Sink := new Sink(); "
           "  public static method Put(s: string) " + put + " end Put; "
           "  public static method Main() "
           "    var i := 0; "
           "    while i < 200 do Put(\"p\" + i.ToString()); i := i + 1; end; "
           "    Console.WriteLine((case K.KeepS of Named(n) => n.Length, "
           "Circle(r) => r)); "
           "  end Main; "
           "end Program;";
}

const char* const kProperty =
    "public property KeepS: Shape := Shape.Circle(0);";

}  // namespace

// Row 1 — THE ISSUE'S REPRO: the construction stored straight into another
// object's property.
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           issue_repro_param_payload_stored_in_foreign_property_spec_35_3) {
    auto r = runAotCheckedLenient(
        withSink(kProperty, "K.KeepS := Shape.Named(s);"));
    didNotCrash(r, 0, "4\n");
}

// Row 2 — THE ISSUE'S LOCAL SPELLING: the construction bound to a local first.
// The local escapes into the property, so it is no armed #6170 owner local
// and its construction retained nothing.
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           issue_repro_local_spelling_stored_in_foreign_property_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        kProperty, "var c := Shape.Named(s); K.KeepS := c;"));
    didNotCrash(r, 0, "4\n");
}

// Row 3 — a PUBLIC FIELD of a public class, which is never an #6170 owner.
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           public_field_of_public_class_target_spec_35_3) {
    auto r = runAotCheckedLenient(withSink(
        "public KeepS: Shape := Shape.Circle(0);",
        "K.KeepS := Shape.Named(s);"));
    didNotCrash(r, 0, "4\n");
}

// Row 4 — the construction is ASSIGNED to the local under a branch (the local
// is declared at another case), then the local is stored.
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           local_reassigned_under_branch_then_stored_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        kProperty,
        "var c := Shape.Circle(1); if s.Length > 0 then c := Shape.Named(s); "
        "end; K.KeepS := c;"));
    didNotCrash(r, 0, "4\n");
}

// Row 5 — a private field of the class's OWN instance that the #6170 scan
// declines as an owner (it is read by an expression-bodied `(case …)`, which
// the scan does not admit): the store is foreign to the owner machinery, so
// the construction takes the reference.
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           own_field_declined_as_owner_spec_35_4) {
    auto r = runAotCheckedLenient(
        std::string("module M; import System; ") + kShape +
        "public class Holder "
        "  private _v: Shape := Shape.Circle(0); "
        "  public method Set(s: string) _v := Shape.Named(s); end Set; "
        "  public method Len(): int => "
        "(case _v of Named(n) => n.Length, Circle(r) => r); "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; var n := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      h.Set(\"p\" + i.ToString()); h.Set(\"q\" + i.ToString()); "
        "      n := n + h.Len(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(n); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
}

// Row 6 — the choice is IMPORTED (the case symbol comes from the
// dependency's interface): both spellings.
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           imported_choice_module_row_spec_35_3) {
    const std::string lib = std::string("module Lib; import System; ") + kShape;
    const std::string app =
        "module App; import System; import Lib; "
        "public class Sink  public property KeepS: Shape := Shape.Circle(0);  "
        "end Sink; "
        "public class Program "
        "  public static readonly K: Sink := new Sink(); "
        "  public static method Put(s: string) K.KeepS := Shape.Named(s); "
        "end Put; "
        "  public static method Put2(s: string) "
        "var c := Shape.Named(s); K.KeepS := c; end Put2; "
        "  public static method Main() "
        "    var i := 0; "
        "    while i < 200 do Put(\"p\" + i.ToString()); "
        "Put2(\"q\" + i.ToString()); i := i + 1; end; "
        "    Console.WriteLine((case K.KeepS of Named(n) => n.Length, "
        "Circle(r) => r)); "
        "  end Main; "
        "end Program;";
    auto r = runModulesLenient({ModuleSource{"Lib", lib}, ModuleSource{"App", app}},
                               "App");
    didNotCrash(r, 0, "4\n");
}

// CONTROL 1 — the #6170 OWNER field (a private field of a non-public class)
// is still exactly-once: its store retains the borrowed payload and releases
// the old value, and its disposer releases the last, so no second retain may
// land at the construction (no leak, no free).
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           control_owner_field_store_stays_exactly_once_spec_35_4) {
    auto r = runAotChecked(
        "module M; import System; "
        "choice P Ok(v: string), No; end P; "
        "class H "
        "  private V: P := P.No; "
        "  public method Set2(s: string) V := P.Ok(s); end Set2; "
        "  public method Len(): int var n := 0; case V of Ok(var s) => "
        "n := s.Length, No => n := 0 end case; return n; end Len; "
        "end H; "
        "class Program "
        "  static method Step(k: int): int "
        "    using var h := new H(); "
        "    h.Set2(\"p\" + k.ToString()); "
        "    var t := \"t\" + k.ToString(); "
        "    h.Set2(t); "
        "    return h.Len(); "
        "  end Step; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var k in 0..<200 do total := total + Program.Step(k); end; "
        "    Console.WriteLine(total.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

// CONTROL 2 — a local-only construction of the parameter (never stored) still
// only borrows it (no leak).
BEZEL_TEST(choice_case_string_param_foreign_store_9823,
           control_local_only_construction_borrows_spec_28_9) {
    auto r = runAotChecked(
        std::string("module M; import System; ") + kShape +
        "public class Program "
        "  public static method Use(s: string): int "
        "    var c := Shape.Named(s); "
        "    return (case c of Named(n) => n.Length, Circle(r) => r); "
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
