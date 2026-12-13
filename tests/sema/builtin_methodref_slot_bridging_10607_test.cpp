// Spec-derived regression test for issue #10607 — a method reference to a
// BUILT-IN member was REFUSED at a target whose slot bridges a §5.1
// implicit conversion, where the identical USER method reference is
// ADMITTED.
//
// THE RULE. §27.1.1 *Function-type assignability* (v0.361) draws the line
// that decides this issue: "forming a reference from a named method against
// a target type may bridge any §5.1 implicit conversion at a by-value slot,
// because the compiler synthesizes the adapter at the formation site; once
// formed, the value obeys the narrower rule above." §27.6 *Method references*
// (v0.361) says the same of the reference's own type: "A reference's formed
// type is the callee's own signature read as a function type", and of the
// adapter: "Where a slot needs a §5.1 conversion, formation synthesizes an
// adapter, and the adapter is the function value: its formed type is the
// target's."
//
// THE DEFECT. `checkAssignable`'s formation test recognised a §27.6
// FORMATION by its `MethodSymbol` (src/sema/ExprTypecheck.cpp). A BUILT-IN
// member has no user declaration, so it has NO MethodSymbol to be
// recognised by — a primitive head (`double`) has no `ast::MethodDecl` to
// bind one to. The reference was therefore judged as an ALREADY-FORMED
// VALUE, where §27.1.1's narrower rule holds a primitive slot INVARIANT,
// and the widening that §27.6 admits at the formation site was REFUSED:
// "the argument `f` to call to `TakeF` has a type that is not implicitly
// convertible to the target type (§5.1)" — while the USER twin with the very
// same signature was admitted.
//
// THE FIX. The formation test now recognises a built-in member reference by
// its BUILT-IN-MEMBER SHAPE (a member access over a TYPE NAME that carries
// no symbol and whose type is a function type), and codegen's
// primitive-intrinsic thunk (`Emitter::makePrimIntrinsicThunk`,
// src/codegen/LlvmBackend_Layout.cpp) synthesizes the formation-site
// ADAPTER the rule requires: the thunk's user-visible signature is the
// TARGET's, each parameter is converted from the target's type to the
// callee's, and the result is converted back.
//
// THE ROWS. All three rows are RED on the base compiler (the base refuses to
// compile them at all). The MIRRORS — the user twin that must stay ADMITTED,
// the already-formed value that must stay REFUSED, the narrowing that must
// stay REFUSED, and the nullable slot that must stay REFUSED — are NOT
// gtest rows: a row that is green on the base pins nothing (lane contract
// §7), so they are left as conformance-corpus candidates in the lane's probe
// directory (the harvest lane turns them into corpus cases).
//
// THE ROWS' VALUES. Each row READS the answer through the adapter: a
// program that compiles but hands the callee the wrong representation would
// answer `False` where the row expects `True` (the #10607 reproducer), so
// a row that cannot see the answer cannot pass here.
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's repro shape, VERBATIM from issue #10607's "MEASURED" program,
// with the callee READING its argument: `Helper.TakeF(double.IsNaN)` at a
// `(float) -> bool` formal. The formal's parameter type is `float` and the
// built-in's own signature declares `double` (stdlib §9.2 declares
// `IsNaN(value: double): bool`), so the slot bridges the §5.1 widening
// `float -> double` — a conversion at a BY-VALUE slot, which §27.6 admits
// at the formation site.
//
// The answer must be `True`: `float.NaN` widened to `double` is still a NaN,
// and `double.IsNaN` answers `true` for it — so `TakeF` returns 1.
const char kIssueRepro[] = R"bzl(module P;
public class Helper
  public static method TakeF(f: (float) -> bool): int
    if f(float.NaN) then return 1; end if;
    return 0;
  end TakeF;
end Helper;
public class Program
  public static method Main(): int
    Console.WriteLine($"{Helper.TakeF(double.IsNaN)}");
    return 0;
  end Main;
end Program;
)bzl";

// The same reference, bound to a LOCAL whose declared type is the target's.
// §27.6: "the adapter is the function value: its formed type is the
// target's" — so the local's type is `(float) -> bool` and the call through
// it hands the `float` to a `(double) -> bool` callee, bridged by the
// formation-site adapter. The answer is `True` (a NaN stays a NaN across
// the widening).
const char kLocalSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (float) -> bool := double.IsNaN;
    Console.WriteLine($"{f(float.NaN)}");
    return 0;
  end Main;
end Program;
)bzl";

// The RETURN slot of the same rule: §27.6 — "its parameter and return types
// unify with the target's under the standard implicit-conversion rules
// (§5.1)". `int.Parse` is the spec's own method-reference example and its
// own signature declares `Parse(s: string): int` (stdlib §9.1), so at a
// `(string) -> long` formal the RETURN slot bridges the §5.1 widening
// `int -> long`. The value must come back out of the reference: `42`.
const char kReturnSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> long := int.Parse;
    Console.WriteLine($"{f("42")}");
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

// ── #10607: the formation-site bridge at a §5.1 slot ───────────────────────

// ROW 1 — the issue's repro. A built-in member reference at a formal whose
// parameter slot bridges a §5.1 widening is ADMITTED (the adapter is
// synthesized at the formation site — §27.6), and the call through it
// answers the question it asks.
//
// RED on the base compiler: the base REFUSED this program with "the
// argument `f` to call to `TakeF` has a type that is not implicitly
// convertible to the target type (§5.1)".
BEZEL_TEST(sema_builtin_methodref_slot_bridging_10607,
           builtin_reference_is_admitted_at_a_widening_slot) {
    // per §27.6 (v0.361) + §27.1.1 (v0.361) + stdlib §9.2 (v0.355)
    expectStdout(kIssueRepro, "1\n");
}

// ROW 2 — the same reference at a LOCAL whose declared type is the target's.
// §27.6: "the adapter is the function value: its formed type is the
// target's" — so the local carries the TARGET's signature and the call
// through it bridges the slot. The answer is `True` (§8.5 renders a `bool`
// as `True`/`False`).
//
// RED on the base compiler: the base REFUSED this program with "the
// initializer for `f` has a type that is not implicitly convertible to the
// target type (§5.1)".
BEZEL_TEST(sema_builtin_methodref_slot_bridging_10607,
           builtin_reference_in_a_local_slot_bridges_and_computes) {
    // per §27.6 (v0.361) + §27.1.1 (v0.361) + stdlib §9.2 (v0.355)
    expectStdout(kLocalSlot, "True\n");
}

// ROW 3 — the RETURN slot of the same rule: the reference's own result is
// bridged into the target's return slot (`int -> long`), and the value comes
// back out of the reference.
//
// RED on the base compiler: the base REFUSED this program with "the
// initializer for `f` has a type that is not implicitly convertible to the
// target type (§5.1)".
BEZEL_TEST(sema_builtin_methodref_slot_bridging_10607,
           builtin_reference_return_slot_widening_is_bridged) {
    // per §27.6 (v0.361) + §27.1.1 (v0.361) + stdlib §9.1 (v0.355)
    expectStdout(kReturnSlot, "42\n");
}
