// Regression tests for issue #10155 — spec §15.4 "Collection literals" and
// §14.1 "Generic declarations" (v0.361).
//
// THE DEFECT. A COLLECTION LITERAL passed to a GENERIC RECORD's constructor
// arrived EMPTY: the literal's elements were lost, the stored collection
// reported `Count == 0`, and the construction itself was DECLINED — the
// compiler's own diagnostic said so ("internal: lowerLocalDecl's initializer
// expression failed to lower to a value for this local's slot (degraded to a
// zero-initialized value) — #2434") and the local was degraded to a
// zero-initialized value.
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type: a type
// annotation, or the parameter type of a method call." — and the parameter
// type of `R<T>`'s constructor at the instantiation `T := Array<int>` IS
// `Array<int>` (§14.1: "An instantiation of a generic declaration is the
// constructed type or constructed member obtained by substituting type
// arguments for its type parameters"), so the literal `[500, 7]` must produce
// an `Array<int>` of TWO elements.
//
// THE LAYER. CODEGEN, not sema. The record is built on a path of its own —
// `buildRecordValue` (src/codegen/LlvmBackend_Exprs2.cpp) — which never saw
// the constructed record's own type-argument bindings, so the literal was
// materialized against the formal's RAW DECLARED type (the bare type
// parameter `T`). With no §15.4 target the materializer returned null and the
// WHOLE CONSTRUCTION was declined.
//
// MEASURED on the base (the #10135 tip, 0f52cff9c), the issue's repro
// verbatim:
//     warning: internal: lowerLocalDecl's initializer expression failed to
//       lower to a value for this local's slot (degraded to a zero-initialized
//       value) — #2434
//     count=0
// and the constructor's own body did not run at all.
//
// THE ADMITTING TWIN (the row's positive control). The very same record
// WITHOUT the type parameter — `record R` with a `constructor(v: Array<int>)`
// — is ADMITTED and prints `count=2` on the base. The generic form must
// answer the same: at `R<Array<int>>` the formal `v: T` HAS the type
// `Array<int>` (§14.1), so the literal is the same `Array<int>` of two
// elements. (The twin is a control, not a gtest row — see the lane contract
// §7: a row that is green on the base pins nothing.)
//
// THE FIX. `lowerNew` now installs the constructed RECORD's own type-argument
// bindings around the record construction — the same #4813 mechanism
// (`calleeFormalSubstParams_` / `calleeFormalSemaSubst_`) the class-
// constructor path (#10135) and the method-call path use, so the three paths
// cannot drift.

#include <iostream>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and the EXACT expected output was produced.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

// The issue's own repro, VERBATIM (the program text of #10155), plus the
// constructor-body marker that shows whether the constructor ran at all.
//
// The `ctor-ran` line is the second half of the diagnosis: on the base the
// construction was DECLINED, so the constructor body never executed. The row
// therefore pins two things at once — the literal's element count (the
// issue's symptom) and the constructor body's execution (the mechanism).
const char* kIssueRepro =
    "module M;\n"
    "public record R<T>\n"
    "  public v: T;\n"
    "  public constructor(v: T) Console.WriteLine(\"ctor-ran\"); this.v := v; "
    "end constructor;\n"
    "end R;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    var r := new R<Array<int>>([500, 7]);\n"
    "    Console.WriteLine(\"count=\" + r.v.Count.ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The 200× loop: each iteration constructs an `R<Array<int>>` from a
// collection literal, so the materialized collection AND the constructed
// record are allocated 200 times. The row is on the CHECKED oracle
// (tests/README.md: a leak row must be on `runAotChecked` — `runAot` does not
// leak-check, not even under `gate.sh --full`, so a leak row there would
// pass on BOTH sides of its fix).
//
// The printed TOTAL is the value oracle: 200 × 2 elements = 400. On the base
// the construction is declined, so the total is 0 — the row is RED there for
// the VALUE reason as well as the leak reason.
const char* kLoop200 =
    "module M;\n"
    "public record R<T>\n"
    "  public v: T;\n"
    "  public constructor(v: T) this.v := v; end constructor;\n"
    "end R;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var r := new R<Array<int>>([500, 7]);\n"
    "      total := total + r.v.Count;\n"
    "    end;\n"
    "    Console.WriteLine(\"loop-total=\" + total.ToString());\n"
    "  end Main;\n"
    "end C;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (the #10135 tip, 0f52cff9c): the construction is DECLINED — the
// `#2434` warning is printed, the constructor body does NOT run, and the
// stored collection reads `count=0`. Fixed: "ctor-ran" / "count=2" — the
// constructor body runs and the literal keeps BOTH of its elements.
// ===========================================================================
BEZEL_TEST(generic_record_collection_literal_target_10155,
           the_issue_repro_the_literal_keeps_its_elements) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, "ctor-ran\ncount=2\n");
}

// ===========================================================================
// ROW 2 — THE SAME CONSTRUCTION LOOPED 200×, on the CHECKED oracle.
//
// The literal is materialized at the formal's type at THIS instantiation, so
// the collection IS allocated (the base never allocated it) — the row also
// pins that the materialized temporary is disposed EXACTLY ONCE (no leak, no
// double-free).
// ===========================================================================
BEZEL_TEST(generic_record_collection_literal_target_10155,
           loop_200x_is_leak_free_and_keeps_every_element) {
    JitResult r = runAotChecked(kLoop200);
    didNotCrash(r, 0, "loop-total=400\n");
    assertNoLeak(r);
}
