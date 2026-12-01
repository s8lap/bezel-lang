// Regression tests for issue #9585 — a `where T: value` type parameter
// FORWARDED to another `where T: value` generic was REFUSED.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §14.2 (v0.361), *Constraints*, the `value` row: "where T: value |
//     Non-nullable value types — records, enums, choices, primitives, inline
//     arrays (all forms), the unit type."
//
//   * spec §14.2 (v0.361), *A type parameter as the type argument*, case 1:
//     "The argument is a type parameter `P` — a field `C<W>` in `class Box<W>`,
//     a call `G<U>(…)` at written or inferred type arguments in the body of
//     `F<U>`: the constraint is decided at that site, by `P`'s own
//     constraints. `P` satisfies the constraint exactly when its constraints
//     guarantee it at every substitution they admit, as a matter of language
//     rule — an ordinary interface's conforming set is open, so an interface
//     bound excludes only what a language rule excludes."
//
//     A parameter declared `where P: value` is a value type at EVERY
//     substitution it admits, so it satisfies `where T: value`, and the call
//     `G.Id<T>(x)` inside such a body is legal.
//
// THE DEFECT (measured on `r30-c1` @ 577ecfcba, the lane's base).
//
//   The CALL site's constraint-satisfaction check classified the type
//   argument by its SHAPE (`ExprTC::checkMethodGenericConstraints`'s
//   `refKindOf`), and a type parameter in scope is a declaration-less Named
//   TypeRef — the shape `refKindOf`'s built-in-named fallback reads as a
//   REFERENCE type (`return 1`). So the `value` arm refused it:
//
//     type argument `T` does not satisfy the constraint `where T: value`
//     (§14.2)
//
//   at the `G.Id<T>(x)` line inside `Fwd<T> where T: value` — a program the
//   spec admits, and one the DECLARATION site already admitted (the field
//   twin `class Box<W> where W: value` with a `Maker<W>` field was accepted
//   by #5998's `paramGuarantees`, which reads the same clauses this way).
//
//   The two sites disagreed about the same question; the rule itself is now
//   ONE authority (`sema::typeParamGuarantees`, src/sema/GenericParams.hpp),
//   read by both.
//
// ORACLE. `runAot` / `runAotChecked` — the AOT path, the strict oracle. The
// accepting rows assert the EXACT STDOUT and the exit code, never "no
// diagnostic was produced".
//
// THE ADMITTING TWINS — the same shape with a legal value that is green on
// the base too (`where P: class` forwarded to `where T: class`; an
// unconstrained `P` forwarded to `where T: value`, still REFUSED; the field
// twin `class Box<W> where W: value` with a `Maker<W>` field) — are
// conformance-corpus candidates, not gtest rows: a spec sentence decides
// them, and they pin nothing here (lane contract §7). They are handed to the
// harvest lane under this lane's `probes/corpus-candidates/` directory.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// THE ISSUE'S REPRO, VERBATIM (§14.2 *A type parameter as the type argument*
// case 1): a `where T: value` type parameter `T` forwarded as the type
// argument of another `where T: value` generic.
//
// Pre-fix: refused at compile time — "type argument `T` does not satisfy the
// constraint `where T: value` (§14.2)" — and the program never ran.
const char* kIssueRepro =
    "module Conf;\n"
    "public record P(Name: string, Age: int);\n"
    "public class G\n"
    "  public static method Id<T>(x: T): T where T: value => x;\n"
    "  public static method Fwd<T>(x: T): T where T: value => G.Id<T>(x);\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var p := G.Fwd<P>(new P(\"a\", 1));\n"
    "    Console.WriteLine(p.Name);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape, looped 200 times: the `P` allocated per iteration owns a
// `string`, so 200 iterations are 200 heap blocks — a per-iteration leak in
// the forwarded instantiation would show as 200 leaked allocations rather
// than hiding under the sanitizer's noise. The printed line is the ROW'S
// DATA (the record's own `Age`, summed), so a fix that admitted the program
// without forwarding the value correctly would fail here.
//
// Pre-fix: refused at compile time — the program never ran.
const char* kLoopRepro =
    "module Conf;\n"
    "public record P(Name: string, Age: int);\n"
    "public class G\n"
    "  public static method Id<T>(x: T): T where T: value => x;\n"
    "  public static method Fwd<T>(x: T): T where T: value => G.Id<T>(x);\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var p := G.Fwd<P>(new P(\"a\", 1));\n"
    "      total := total + p.Age;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The ENCLOSING TYPE's type parameter, forwarded from an instance method —
// the same §14.2 case-1 shape, one scope out.
//
// Pre-fix: refused at compile time — "type argument `W` does not satisfy the
// constraint `where T: value` (§14.2)".
const char* kClassParamRepro =
    "module Conf;\n"
    "public record P(Name: string, Age: int);\n"
    "public class Box<W> where W: value\n"
    "  public method Id<T>(x: T): T where T: value => x;\n"
    "  public method Fwd(x: W): W => Id<W>(x);\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<P>();\n"
    "    var p := b.Fwd(new P(\"a\", 1));\n"
    "    Console.WriteLine(p.Name);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The §14.2 refusal text the MUST-STILL-REFUSE shape carries — a corpus
// candidate, not a gtest row (it is green on the base too, so it pins
// nothing here): "type argument `T` does not satisfy the constraint
// `where T: value` (§14.2)".

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's own repro. A `where T: value` type parameter forwarded
// to another `where T: value` generic is ADMITTED, and the program prints
// the record's name — the value the forwarding actually carried.
//
// Pre-fix: refused at compile time — "type argument `T` does not satisfy the
// constraint `where T: value` (§14.2)". The program never ran.
// ---------------------------------------------------------------------------
BEZEL_TEST(value_type_param_forwarded_9585,
           issue_repro_value_param_forwarded_to_value_generic_is_admitted) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("a\n"));
}

// ---------------------------------------------------------------------------
// ROW 2 — the same shape looped 200 times under the CHECKED AOT path (ASan
// over the generated module plus LeakSanitizer at exit). The record allocated
// per iteration owns a `string`, so 200 iterations are 200 heap blocks: a
// per-iteration leak in the forwarded instantiation would show as 200 leaked
// allocations rather than hiding under the sanitizer's noise.
//
// This row is the suite's boundary control (lane contract §7): the corpus
// cannot express a 200-iteration leak check over the ADMITTED program.
//
// Pre-fix: refused at compile time — the program never ran.
// ---------------------------------------------------------------------------
BEZEL_TEST(value_type_param_forwarded_9585,
           value_param_forwarded_200x_leaks_nothing) {
    JitResult r = runAotChecked(kLoopRepro);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// ROW 3 — the same §14.2 case-1 shape with the type parameter OWNED BY THE
// ENCLOSING TYPE (`class Box<W> where W: value`), forwarded from an instance
// method. The parameter is declared on the type, not on the method, and the
// fix reads both sources.
//
// Pre-fix: refused at compile time — "type argument `W` does not satisfy the
// constraint `where T: value` (§14.2)".
// ---------------------------------------------------------------------------
BEZEL_TEST(value_type_param_forwarded_9585,
           class_level_value_param_forwarded_to_value_generic_is_admitted) {
    JitResult r = runAot(kClassParamRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("a\n"));
}
