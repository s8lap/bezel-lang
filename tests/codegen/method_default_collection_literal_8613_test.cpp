// Regression tests for issue #8613 — spec §15.4 "Collection literals" and
// §22.5 "Optional parameters and named arguments" (v0.361).
//
// THE DEFECT. A call that OMITS a parameter whose default is a COLLECTION
// LITERAL (`xs: Array<int> := [1, 2, 3]`) skipped the call entirely: the
// callee's body never ran and the call yielded `0`, with the #2434 note
// ("lowerLocalDecl's initializer expression failed to lower to a value for
// this local's slot (degraded to a zero-initialized value)") at the call's own
// local declaration.
//
// MEASURED on the base (r30-c1 @ 315d0300a), the issue's repro verbatim:
//
//     warning: internal: lowerLocalDecl's initializer expression failed to
//     lower to a value for this local's slot (degraded to a zero-initialized
//     value) — #2434
//     r=0
//     n=10 count=3
//     explicit=13
//
// (the body's own `n=10 count=3` line is missing for the omitted-default call,
// and `r` is `0`; the EXPLICIT call's line and `explicit=13` are correct).
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type: a type
// annotation, or the parameter type of a method call." — and a default
// parameter value IS one of §14.5's written-declared-type positions ((iii) "a
// default parameter value"), so the PARAMETER's declared type is the literal's
// target type. §22.5 *Evaluation timing*: "each call that omits a parameter
// materializes the default expression's value fresh, per call", so `AW(10)`
// must run the body, print `n=10 count=3` and return `13`.
//
// THE LAYER. CODEGEN, not sema — the same layer and the same omission the
// primary-constructor default path had before #7046 (v0.340), which
// materializes a collection-literal default against the parameter's declared
// type (`positionalParamDefaultValue` → `lowerPositionalSlotLiteral`). The
// METHOD path materializes an omitted default in ONE place —
// `Emitter::fillOmittedParamDefaults` (src/codegen/LlvmBackend_Assign.cpp) —
// and it lowered the default with `lowerExpr`, which returns null for a
// `CollectionLiteralExpr` (there is nothing to lower it AT). The fill then
// declined the WHOLE call, so the call expression degraded to a zero-filled
// value and the body never ran. The EXPLICIT-argument arm of the same
// `buildOrderedArgs` already materialized a collection literal against the
// formal's type (#999); the omitted-default arm did not.
//
// The constructor twin the issue names (#7051, an EXPLICIT constructor whose
// omitted collection-literal default arrived EMPTY) is the SAME fill — so
// this fix answers #7051's shape too. Its primary-constructor twin (#7046)
// already worked and is pinned by
// tests/codegen/primary_ctor_literal_default_and_base_7046_test.cpp.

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

// The issue's own repro, VERBATIM (the program text of #8613).
const char* kIssueRepro =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: Array<int> := [1, 2, 3]): int\n"
    "    Console.WriteLine($\"n={n} count={xs.Count}\");\n"
    "    return xs.Count + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var r := AW(10);\n"
    "    Console.WriteLine($\"r={r}\");\n"
    "    var ys: Array<int> := [1, 2, 3];\n"
    "    Console.WriteLine($\"explicit={AW(10, ys)}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The stdlib's LIST type, with a collection-literal default. (`List<T>` is
// NOT a Bezel type — the name index in `Bezel_For_Code_Generation.md` §5
// lists it among the plausible-but-absent names; `LinkedList<T>` is the
// stdlib's list type, stdlib §4.6.) The shape under test is the same: a
// SEQUENCE collection whose default is a literal.
const char* kListDefault =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: LinkedList<int> := [1, 2, 3]): int\n"
    "    Console.WriteLine($\"n={n} count={xs.Count}\");\n"
    "    return xs.Count + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var r := AW(10);\n"
    "    Console.WriteLine($\"r={r}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A MAP's collection-literal default: the dictionary literal form
// (`[key: value, …]`, §15.4).
const char* kDictDefault =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: Dictionary<string, int> := "
    "[\"a\": 1, \"b\": 2]): int\n"
    "    Console.WriteLine($\"n={n} count={xs.Count}\");\n"
    "    return xs.Count + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var r := AW(10);\n"
    "    Console.WriteLine($\"r={r}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The INSTANCE-method face of the same shape: an omitted default on a
// non-static method's parameter.
const char* kInstanceDefault =
    "module M;\n"
    "public class Program\n"
    "  public method AW(n: int, xs: Array<int> := [1, 2, 3]): int\n"
    "    Console.WriteLine($\"n={n} count={xs.Count}\");\n"
    "    return xs.Count + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var p := new Program();\n"
    "    var r := p.AW(10);\n"
    "    Console.WriteLine($\"r={r}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The 200× loop: each iteration OMITS the parameter, so the default is
// materialized FRESH per call (§22.5 *Evaluation timing*) — 200 collections
// are allocated and 200 of them are disposed. The row is on the CHECKED
// oracle (tests/README.md: a leak row must be on `runAotChecked` — `runAot`
// does not leak-check, not even under `gate.sh --full`, so a leak row there
// would pass on BOTH sides of its fix).
//
// The printed TOTAL is the value oracle: 200 × 13. On the base the call is
// skipped entirely, so the total is 0 — the row is RED there for the VALUE
// reason as well as the leak reason.
const char* kLoop200 =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: Array<int> := [1, 2, 3]): int\n"
    "    return xs.Count + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      total := total + AW(10);\n"
    "    end for;\n"
    "    Console.WriteLine($\"total={total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (r30-c1 @ 315d0300a): "r=0\nn=10 count=3\nexplicit=13\n" — the
// omitted-default call was SKIPPED, so the body's own line never printed and
// `r` was 0. Fixed: the body runs, the default is materialized (count=3),
// and the call yields 13.
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_8613,
           issue_repro_the_omitted_default_is_materialized_and_the_body_runs) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0,
                "n=10 count=3\n"
                "r=13\n"
                "n=10 count=3\n"
                "explicit=13\n");
}

// ===========================================================================
// ROW 2 — THE SAME SHAPE ON THE STDLIB'S LIST TYPE (`LinkedList<int>`).
//
// Base: "r=0" — the call was skipped. Fixed: "n=10 count=3" / "r=13".
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_8613,
           linkedlist_default_is_materialized) {
    JitResult r = runAot(kListDefault);
    didNotCrash(r, 0, "n=10 count=3\nr=13\n");
}

// ===========================================================================
// ROW 3 — A MAP'S LITERAL DEFAULT (the dictionary literal form).
//
// Base: "r=0" — the call was skipped. Fixed: "n=10 count=2" / "r=12".
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_8613,
           dictionary_default_is_materialized) {
    JitResult r = runAot(kDictDefault);
    didNotCrash(r, 0, "n=10 count=2\nr=12\n");
}

// ===========================================================================
// ROW 4 — THE INSTANCE-METHOD FACE.
//
// Base: "r=0" — the call was skipped. Fixed: "n=10 count=3" / "r=13".
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_8613,
           instance_method_default_is_materialized) {
    JitResult r = runAot(kInstanceDefault);
    didNotCrash(r, 0, "n=10 count=3\nr=13\n");
}

// ===========================================================================
// ROW 5 — THE SAME CALL LOOPED 200×, ON THE CHECKED ORACLE.
//
// The default is materialized FRESH per call (§22.5 *Evaluation timing*), so
// 200 collections are allocated — the row also pins that each materialized
// temporary is disposed EXACTLY ONCE (no leak, no double-free).
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_8613,
           loop_200x_is_leak_free_and_materializes_per_call) {
    JitResult r = runAotChecked(kLoop200);
    didNotCrash(r, 0, "total=2600\n");
    assertNoLeak(r);
}
