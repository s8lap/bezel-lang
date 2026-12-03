// Regression tests for issue #10214 — spec §15.4 "Collection literals",
// §22.5 "Optional parameters and named arguments", §15.1 "Inline arrays"
// (v0.361).
//
// THE DEFECT. A call that OMITS a parameter whose default is a COLLECTION
// LITERAL at an INLINE-ARRAY target (`xs: [3]int := [1, 2, 3]` — a §15.1
// VALUE type, not a heap collection) never materialized the default. The
// heap-collection materializer declines an inline-array target (an inline
// aggregate is built IN PLACE — a stack alloca, element by element, then
// loaded — which is a different conversion from the heap one), so the fill
// declined the WHOLE call: the callee's body never ran, the call yielded 0,
// and the call's own local declaration printed the #2434 note ("lowerLocalDecl's
// initializer expression failed to lower to a value for this local's slot
// (degraded to a zero-initialized value)").
//
// MEASURED on the base (r30-c1 @ 230d0e1be), the issue's repro verbatim:
//
//     warning: internal: lowerLocalDecl's initializer expression failed to
//     lower to a value for this local's slot (degraded to a zero-initialized
//     value) — #2434
//     r=0
//
// (the body's own `n=10 len=3 e0=1 e2=3` line never printed, and `r` was 0).
//
// The PRIMARY-CONSTRUCTOR face of the same shape was broken differently —
// SILENTLY: the default was never materialized either, so the slot kept its
// zero default, and the constructed object carried a ZERO-FILLED array: the
// EXTENT was right (it is a property of the type) and the CONTENT was zeros.
//
//     n=300 e0=0 e2=0
//
// (`e0`/`e2` must be 1/3, so `n` must be 313.)
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type" — and a default
// parameter value IS one of §17.7's written-declared-type positions ((iii) "a
// default parameter value"; §14.5's target contexts include it), so the
// PARAMETER's declared type is the literal's target type. §22.5 *Evaluation
// timing*: "each call that omits a parameter materializes the default
// expression's value fresh, per call", so `AW(10)` must run the body, print
// `n=10 len=3 e0=1 e2=3` and return 13. §15.1 makes the inline array a VALUE
// type: it is copied by value, has no allocation, and therefore no disposal.
//
// THE LAYER. CODEGEN, not sema — the shape is ADMITTED: the EXPLICIT argument
// at the same formal already works (`AW(10, [1, 2, 3])` prints `len=3 e0=1`),
// so only the omitted-default path was broken.
//
// The METHOD path materializes an omitted default in ONE place — `Emitter::
// fillOmittedParamDefaults` (src/codegen/LlvmBackend_Assign.cpp) — and it
// materialized the default with the HEAP-collection materializer, which
// declines an inline-array target. The PRIMARY-CONSTRUCTOR path materializes
// its §22.5 default in `Emitter::positionalParamDefaultValue`
// (src/codegen/LlvmBackend_Exprs2.cpp), through the same heap materializer.
//
// The construction used here is the EXPLICIT-argument arm's own
// (`buildOrderedArgs`, #1382): the `[N x T]` aggregate is built IN PLACE —
// zeroed first, then one store per element, the loop bounded by the declared
// extent — and loaded BY VALUE. The element conversion is that arm's
// `coerceToNullableSlot` (an element of nullable-VALUE type occupies the
// tagged `{hasValue, T}` slot, §15.1), NOT the shared "materialize this
// literal against this target type" helper's, which stores such an element
// unconverted — that is the sibling defect #10215.
//
// The sibling of this issue is #8613 (the HEAP-collection target
// `xs: Array<int> := [1, 2, 3]`), fixed in 03ac891c0 and pinned by
// tests/codegen/method_default_collection_literal_8613_test.cpp.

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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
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

// The issue's own repro, VERBATIM (the program text of #10214).
const char* kIssueRepro =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: [3]int := [1, 2, 3]): int\n"
    "    Console.WriteLine($\"n={n} len={xs.Length} e0={xs[0]} e2={xs[2]}\");\n"
    "    return xs.Length + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var r := AW(10);\n"
    "    Console.WriteLine($\"r={r}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The PRIMARY-CONSTRUCTOR face, VERBATIM (the program text of #10214). The
// class's primary-constructor parameter carries the same inline-array literal
// default.
const char* kPrimaryCtorRepro =
    "module M;\n"
    "public class X(xs: [3]int := [1, 2, 3])\n"
    "  public method N(): int => xs.Length * 100 + xs[0] * 10 + xs[2];\n"
    "  public method E0(): int => xs[0];\n"
    "  public method E2(): int => xs[2];\n"
    "end X;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var x := new X();\n"
    "    Console.WriteLine($\"n={x.N()} e0={x.E0()} e2={x.E2()}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A `[2]string` default, looped 200×: each iteration OMITS the parameter, so
// the default is materialized FRESH per call (§22.5 *Evaluation timing*). The
// element type is a runtime-managed reference (`string`), so the row also
// pins that the materialization neither leaks nor double-frees.
//
// The printed TOTAL is the value oracle: 200 × (2 + 10) = 2400. On the base
// the call is skipped entirely, so the total is 0 — the row is RED there for
// the VALUE reason as well as the leak reason.
const char* kStringLoop200 =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: [2]string := [\"a\", \"b\"]): int\n"
    "    return xs.Length + n;\n"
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

// The MIXED pair: one call OMITS the parameter (the default is materialized)
// and one SUPPLIES the literal EXPLICITLY (the shape that already worked).
// The two must agree — a fix that changed the explicit arm would show here.
const char* kMixedOmittedSupplied =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: [3]int := [1, 2, 3]): int\n"
    "    Console.WriteLine($\"n={n} len={xs.Length} e0={xs[0]} e2={xs[2]}\");\n"
    "    return xs.Length + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var omitted := AW(10);\n"
    "    Console.WriteLine($\"omitted={omitted}\");\n"
    "    var supplied := AW(20, [4, 5, 6]);\n"
    "    Console.WriteLine($\"supplied={supplied}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A NULLABLE-VALUE element type (`[3]int?`, §15.1): the element occupies the
// tagged `{hasValue, T}` slot, so the materialization must WRAP the element
// into it. This is the element conversion the EXPLICIT-argument arm uses
// (#1382) and the one the shared "materialize against this target type"
// helper does NOT do (it stores the element unconverted, so its read-back is
// uninitialised stack memory — #10215). The row pins the omitted-default
// path's conversion, so a change that routed this default through that
// helper would read garbage here instead of `1`/`3`.
const char* kNullableElement =
    "module M;\n"
    "public class Program\n"
    "  public static method AW(n: int, xs: [3]int? := [1, 2, 3]): int\n"
    "    Console.WriteLine($\"n={n} len={xs.Length} e0={xs[0]} e2={xs[2]}\");\n"
    "    return xs.Length + n;\n"
    "  end AW;\n"
    "  public static method Main(): int\n"
    "    var r := AW(10);\n"
    "    Console.WriteLine($\"r={r}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (r30-c1 @ 230d0e1be): "r=0" — the omitted-default call was SKIPPED,
// so the body's own line never printed and `r` was 0 (with the #2434 note on
// the compiler's stderr). Fixed: the body runs, the default is materialized
// at the parameter's declared type, and the call yields 13.
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_inline_array_10214,
           issue_repro_the_omitted_default_is_materialized_and_the_body_runs) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0,
                "n=10 len=3 e0=1 e2=3\n"
                "r=13\n");
}

// ===========================================================================
// ROW 2 — THE PRIMARY-CONSTRUCTOR FACE (the silent zero-filled array).
//
// Base: "n=300 e0=0 e2=0" — the extent was right and the CONTENT was zeros.
// Fixed: "n=313 e0=1 e2=3".
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_inline_array_10214,
           primary_constructor_default_is_materialized_not_zero_filled) {
    JitResult r = runAot(kPrimaryCtorRepro);
    didNotCrash(r, 0, "n=313 e0=1 e2=3\n");
}

// ===========================================================================
// ROW 3 — A `[2]string` DEFAULT, LOOPED 200×, ON THE CHECKED ORACLE.
//
// The default is materialized FRESH per call (§22.5 *Evaluation timing*), so
// 200 aggregates are built. An inline array is a VALUE type (§15.1) with no
// allocation of its own; the row pins that the materialization neither leaks
// nor double-frees. The row is on the CHECKED oracle (tests/README.md: a leak
// row must be on `runAotChecked` — `runAot` does not leak-check).
//
// Base: "total=0" — the call was skipped. Fixed: "total=2400", no leak.
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_inline_array_10214,
           string_element_default_loop_200x_is_leak_free) {
    JitResult r = runAotChecked(kStringLoop200);
    didNotCrash(r, 0, "total=2400\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 4 — THE MIXED OMITTED / SUPPLIED PAIR.
//
// Base: the omitted call was skipped, so the body's line for it never printed
// and `omitted` was 0 (the supplied call was already correct).
// Fixed: both calls run and both print.
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_inline_array_10214,
           mixed_omitted_and_supplied_arguments_agree) {
    JitResult r = runAot(kMixedOmittedSupplied);
    didNotCrash(r, 0,
                "n=10 len=3 e0=1 e2=3\n"
                "omitted=13\n"
                "n=20 len=3 e0=4 e2=6\n"
                "supplied=23\n");
}

// ===========================================================================
// ROW 5 — A NULLABLE-VALUE ELEMENT TYPE (`[3]int?`).
//
// Base: "r=0" — the call was skipped. Fixed: "n=10 len=3 e0=1 e2=3" / "r=13".
// The element occupies the tagged `{hasValue, T}` slot (§15.1), so the
// materialization must wrap the element into it — the EXPLICIT-argument
// arm's own conversion (#1382). The shared "materialize against this target
// type" helper stores such an element UNCONVERTED (its read-back is
// uninitialised stack memory — #10215), so this row is what pins the
// element conversion of the omitted-default path.
// ===========================================================================
BEZEL_TEST(method_default_collection_literal_inline_array_10214,
           nullable_value_element_default_is_materialized) {
    JitResult r = runAot(kNullableElement);
    didNotCrash(r, 0,
                "n=10 len=3 e0=1 e2=3\n"
                "r=13\n");
}
