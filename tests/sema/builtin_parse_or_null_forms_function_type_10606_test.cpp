// Spec-derived regression test for issue #10606 — a method reference to a
// built-in `*ParseOrNull` formed a SCALAR (the member's own RESULT type)
// instead of a FUNCTION TYPE, so the reference spelling was REFUSED where a
// function value belongs, and ACCEPTED where the scalar belongs.
//
// THE RULE. §27.6 *Method references* (v0.361): "A reference's formed type
// is the callee's own signature read as a function type". The built-in
// `Int32.ParseOrNull` declares `static pure ParseOrNull(s: string): int?`
// (stdlib §9.1; the codegen reference lists the whole integer tower in
// §5.9), so the reference's formed type is `(string) -> int?` — NOT the
// scalar `int?`.
//
// THE DEFECT. The built-in formation site (the primitive-static branch of
// `ExprTC::resolveMemberAccess`, src/sema/ExprTypecheck_Calls.cpp) splits
// its members in two. The arms that use the `methodRef(...)` lambda
// (`int.Parse`, `char.IsDigit`, `string.IsNullOrWhiteSpace`, …) type the
// reference as a FUNCTION in value position and as the member's RESULT type
// in callee position. The `*ParseOrNull` arms called
// `ctx_.setExprType(&ma, <the scalar>)` UNCONDITIONALLY, so the very same
// expression was typed as the scalar `int?` in value position too.
//
// Two consequences, and the second is the worse one:
//
//   * `var f: (string) -> int? := int.ParseOrNull;` was REFUSED — "the
//     initializer for `f` has a type that is not implicitly convertible to
//     the target type (§5.1)" — a FALSE REJECTION of a legal spelling;
//   * `var x: int? := int.ParseOrNull;` was ACCEPTED, with the codegen
//     degradation warning "internal: lowerLocalDecl's initializer
//     expression failed to lower to a value for this local's slot
//     (degraded to a zero-initialized value) — #2434": the reference was
//     never a function at all, and the local held a ZERO.
//
// The second is a SILENT-ACCEPTANCE INVERSION — the compiler admits a
// program whose value is not the value the source asks for. It is the row
// that pins the fix's boundary.
//
// THE FIX. The five `*ParseOrNull` arms now use the same `methodRef(...)`
// lambda the `Parse` arm two dozen lines above already uses, so the access
// forms the FUNCTION type `(string) -> T?` in VALUE position and keeps the
// RESULT type in CALLEE position (`methodRef`'s `bareRef` arm) — the call
// form `int.ParseOrNull("42")` is unchanged.
//
// THE ROWS. All three are RED on the base compiler. The MIRRORS — the
// USER-defined twin that must behave the SAME as the built-in one, and the
// call form that must keep working — are NOT gtest rows: a row that is
// green on the base pins nothing (lane contract §7), so they are left as
// conformance-corpus candidates in the lane's probe directory (the harvest
// lane turns them into corpus cases).
//
// THE ROWS' VALUES. Every row READS the answer: a program that compiles but
// hands back the wrong value would answer `null` where the row expects
// `42`, so a row that cannot see the answer cannot pass here.
#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageCount
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// ROW 1's program — the issue's repro shape, VERBATIM from issue #10606's
// "The defect" block, with the answer READ through the reference: the
// reference is formed at the slot, the slot's type is `(string) -> int?`,
// and the calls through it must parse `42` and yield `null` for `x`.
//
// The stdout is "parsed 42" then "null" — `v` is the parsed `int` (42) and
// `w` is null exactly where `Parse` raises FormatException (stdlib §9.1).
const char kFunctionSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> int? := int.ParseOrNull;
    var v := f("42");
    if v <> null then
      Console.WriteLine($"parsed {v}");
    end if;
    var w := f("x");
    if w = null then
      Console.WriteLine("null");
    end if;
    return 0;
  end Main;
end Program;
)bzl";

// ROW 2's program — the same reference at an INFERRED slot (`var f :=`).
// §27.6's rule does not depend on the slot's spelling: the formed type is
// the function type `(string) -> int?` either way, and the call through the
// inferred binding must parse `42`.
//
// The stdout is "42" — a non-null `int?` renders its payload (§18.5).
const char kInferredSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f := int.ParseOrNull;
    Console.WriteLine($"{f("42")}");
    return 0;
  end Main;
end Program;
)bzl";

// ROW 3's program — the reference bound to a slot of the member's OWN
// RESULT TYPE (`int?`). §5.1 admits no conversion from a function type to a
// nullable primitive, so this must be REFUSED.
//
// This is the SILENT-ACCEPTANCE INVERSION the fix removes: on the base this
// program COMPILED (with the #2434 zero-initialisation degradation
// warning) and `x` held a zero — a value the source never asked for.
const char kScalarSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var x: int? := int.ParseOrNull;
    Console.WriteLine("compiled");
    return 0;
  end Main;
end Program;
)bzl";

// The harness packs the driver's whole stderr into ONE Diagnostic; a leak or
// sanitizer report arrives in its message text.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Compiles, runs, and prints exactly `out`.
void expectStdout(const char* program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ── #10606: a built-in `*ParseOrNull` reference forms a FUNCTION type ───────

// ROW 1 — the issue's repro. The reference is formed at a function-typed
// slot and the calls through it answer the question they ask: `42` parses,
// `x` is null.
//
// RED on the base compiler: the base REFUSED this program with "the
// initializer for `f` has a type that is not implicitly convertible to the
// target type (§5.1)".
BEZEL_TEST(sema_builtin_parse_or_null_forms_function_type_10606,
           builtin_parse_or_null_reference_forms_a_function_type_and_computes) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §9.1 (v0.355)
    expectStdout(kFunctionSlot, "parsed 42\nnull\n");
}

// ROW 2 — the same reference at an INFERRED slot. The formed type is the
// function type whichever way the slot is spelled, and the call through the
// inferred binding must parse `42`.
//
// RED on the base compiler: the base REFUSED this program with "cannot call
// a value of type `?int` — only function-typed values are callable (§27.7)".
BEZEL_TEST(sema_builtin_parse_or_null_forms_function_type_10606,
           builtin_parse_or_null_reference_at_an_inferred_slot_is_callable) {
    // per §27.6 (v0.361) + §27.7 (v0.361) + stdlib §9.1 (v0.355)
    expectStdout(kInferredSlot, "42\n");
}

// ROW 3 — the BOUNDARY: the same reference bound to a slot of the member's
// own RESULT TYPE (`int?`). §5.1 admits no conversion from a function type
// to a nullable primitive, so this must be REFUSED with §5.1's own
// sentence.
//
// The diagnostic must not be DOUBLED by an `internal:` diagnostic: the
// base's shape was an ACCEPT with a codegen degradation warning, and a
// refusal that also carries the degradation diagnostic would report the
// defect twice instead of refusing it once.
//
// RED on the base compiler: the base ACCEPTED this program (with the
// #2434 zero-initialisation degradation warning), so the refusal the row
// demands did not happen — the SILENT-ACCEPTANCE INVERSION.
BEZEL_TEST(sema_builtin_parse_or_null_forms_function_type_10606,
           builtin_parse_or_null_reference_at_a_scalar_slot_is_refused) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §9.1 (v0.355)
    auto r = runAot(kScalarSlot);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `x` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    // The §5.1 refusal stands ALONE: no `internal:` diagnostic may ride
    // along with it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "internal:"), 0);
}
