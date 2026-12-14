// Spec-derived regression test for issue #10712 — a built-in static method
// taken as a VALUE (`DateTime.Parse`, `Guid.Parse`, `Guid.NewGuid`) was left
// UNTYPED, so the slot's conversion check had NOTHING TO CONVERT: the
// reference was accepted at EVERY slot, and at the slot the member's own
// result type names it SILENTLY YIELDED A ZERO value.
//
// THE RULE. spec §27.6 (v0.361) *Method references*:
//
//     "A reference's **formed type** is the callee's own signature read as a
//      function type …"
//
// and stdlib §2.5 / §2.6 (v0.361) declare the members' signatures —
// `Parse(s: string): DateTime` / `Parse(s: string): DateOnly` /
// `Parse(s: string): TimeOnly` (§2.5), `Parse(s: string): Guid` and
// `NewGuid(): Guid` (§2.6). So the formed types are `(string) -> DateTime`,
// `(string) -> DateOnly`, `(string) -> TimeOnly`, `(string) -> Guid` and
// `() -> Guid`.
//
// §27.6: "The reference's signature must be compatible with the target
// function type: its parameter and return types unify with the target's under
// the standard implicit-conversion rules (§5.1)". ⇒ THE SLOT THE FORMED TYPE
// NAMES IS ADMITTED, and the MISMATCHED ONES ARE REFUSED.
//
// This is the SAME rule the SCALAR twin already obeys (`int.Parse`, stdlib
// §9.1; issue #10606): `var x: int := int.Parse;` and
// `var f: (int) -> int := int.Parse;` are ALREADY REFUSED with §5.1's own
// sentence on the base, so the class-typed family must agree with it.
//
// THE DEFECT. `ExprTC::resolveMemberAccess` (src/sema/ExprTypecheck_Calls.cpp)
// types the built-in VALUE heads' PROPERTIES and INSTANCE members, and the
// #10693 arm types the `*ParseOrNull` family as a reference — but the OTHER
// static members of the same heads (`Parse`, `NewGuid`) were left UNTYPED in
// VALUE position. The reference therefore carried NO source type, and the
// §5.1 gate — which converts the source type into the target's — had nothing
// to convert: the reference was accepted at `(int) -> int` AND at its own
// result type's slot alike.
//
// THE SYMPTOM IS A SILENT WRONG ANSWER, NOT A COMPILE ERROR. On the base the
// program COMPILED (with the warning "internal: lowerLocalDecl's initializer
// expression failed to lower to a value for this local's slot (degraded to a
// zero-initialized value) — #2434"), the local held a ZERO-INITIALISED value,
// and the program printed `0001-01-01T00:00:00` (a ZERO `DateTime`, not a
// parse) — or the all-zero Guid (not a new Guid). A call through the
// reference SEGFAULTED (run exit code 139). That is a SILENT-ACCEPTANCE
// INVERSION — the compiler admits a program whose value is not the value the
// source asks for.
//
// THE FIX. The class-typed `Parse` / `NewGuid` members form their FORMED
// TYPE in VALUE position (the callee position keeps the call path's own
// result type, exactly as the #10693 arm splits them), and codegen backs the
// reference with the same thunk the primitive intrinsics use — lowering the
// built-in's own call, so the reference and the call cannot disagree about
// what the member computes.
//
// `DateTime.TryParse` / `Guid.TryParse` are NOT touched: their `out` slot is
// the OPEN spec question #10688 (§27.6 — can a member with an `out` slot be
// formed as a method reference?; the closure ABI cannot express an `out`
// slot). That half must not be guessed at.
//
// THE ROWS. All four are RED on the base compiler, each for the reason the
// defect has: ROW 1 and ROW 4 compile on the base and then SEGFAULT, so the
// answer the row reads is missing; ROW 2 and ROW 3 are ACCEPTED on the base
// (with the #2434 degradation warning) where the spec requires a refusal.
//
// THE MIRRORS — `Guid.Parse` at its formed-type slot, the `DateOnly` /
// `TimeOnly` heads, the SCALAR twin and the USER-defined twin — are NOT gtest
// rows: a row that is green on the base pins nothing (lane contract §7), so
// they are left as conformance-corpus candidates in the lane's probe
// directory (the harvest lane turns them into corpus cases).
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

// ROW 1's program — the reference at the slot its FORMED TYPE names:
// `(string) -> DateTime`. §27.6: "A reference's formed type is the callee's
// own signature read as a function type", and stdlib §2.5 declares
// `Parse(s: string): DateTime` — so the slot is admitted, and the call
// through the reference must PARSE.
//
// The stdout is the PARSED VALUE — the answer the program asks for, not
// merely "it compiled".
const char kFormedTypeSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> DateTime := DateTime.Parse;
    var x := f("2020-01-02T03:04:05");
    Console.WriteLine(x);
    return 0;
  end Main;
end Program;
)bzl";

// ROW 2's program — the reference bound to a slot of the member's own RESULT
// TYPE (`DateTime`, not the function type). The reference's VALUE is a
// function, and §5.1 lists no conversion from a function type to a value
// type, so this must be REFUSED with §5.1's own sentence.
//
// On the base this program COMPILED, RAN and printed `0001-01-01T00:00:00` —
// a ZERO `DateTime`, not a parse. The slot's conversion check had nothing to
// convert, so it fired for no slot at all.
const char kResultTypeSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var x: DateTime := DateTime.Parse;
    Console.WriteLine(x);
    return 0;
  end Main;
end Program;
)bzl";

// ROW 3's program — the reference at a MISMATCHED function-typed slot:
// `(int) -> int`. The formed type is `(string) -> DateTime`; the slot's
// parameter type is `int`, which the callee's `string` parameter does not
// accept, so this must be REFUSED with §5.1's own sentence.
//
// On the base this program COMPILED and printed `compiled` — the reference was
// admitted at a slot its signature does not fit.
const char kMismatchedFunctionSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (int) -> int := DateTime.Parse;
    Console.WriteLine("compiled");
    return 0;
  end Main;
end Program;
)bzl";

// ROW 4's program — `Guid.NewGuid` at the slot ITS formed type names:
// `() -> Guid` (stdlib §2.6 declares `NewGuid(): Guid` — no parameter at
// all). The reference is admitted there, and the call through it must MINT A
// NEW GUID — not the all-zero one the degraded local held on the base.
//
// The stdout is `False`: the minted Guid is not `Guid.Empty`.
const char kNewGuidSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: () -> Guid := Guid.NewGuid;
    var g := f();
    Console.WriteLine(g = Guid.Empty);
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

// ── #10712: a class-typed built-in `Parse` / `NewGuid` reference forms its
// FORMED TYPE, and the call through it computes ───────────────────────────────

// ROW 1 — the issue's repro, at the slot the FORMED TYPE names. The
// reference is admitted there, and the call through it PARSES — the row
// reads the PARSED VALUE, not merely "it compiled".
//
// RED on the base compiler: the base ACCEPTED this program (with the #2434
// zero-initialisation degradation warning) and the call through the degraded
// local SEGFAULTED — no stdout at all, and the run's exit code 139.
BEZEL_TEST(sema_builtin_class_parse_forms_function_type_10712,
           class_parse_reference_at_its_formed_type_slot_computes_the_parsed_value) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §2.5 (v0.361)
    expectStdout(kFormedTypeSlot, "2020-01-02T03:04:05\n");
}

// ROW 2 — the BOUNDARY: the same reference bound to a slot of the member's own
// RESULT TYPE. The reference's value is a FUNCTION; §5.1 lists no conversion
// from a function type to a value type, so this must be REFUSED with §5.1's
// own sentence — the same sentence the SCALAR twin (`int.Parse` at an `int`
// slot) already produces on the base.
//
// The diagnostic must not be DOUBLED by an `internal:` diagnostic: the base's
// shape was an ACCEPT with a codegen degradation warning, and a refusal that
// also carried the degradation would report the defect twice.
//
// RED on the base compiler: the base ACCEPTED this program (with the #2434
// zero-initialisation degradation warning) and printed `0001-01-01T00:00:00`
// — a ZERO `DateTime`, not a parse. The SILENT-ACCEPTANCE INVERSION.
BEZEL_TEST(sema_builtin_class_parse_forms_function_type_10712,
           class_parse_reference_at_the_result_type_slot_is_refused) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + §27.1.1 (v0.361) + stdlib §2.5 (v0.361)
    auto r = runAot(kResultTypeSlot);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `x` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    // The §5.1 refusal stands ALONE: no `internal:` diagnostic may ride
    // along with it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "internal:"), 0);
}

// ROW 3 — the MISMATCHED function-typed slot: `(int) -> int`. The formed
// type's parameter is `string`; the slot's is `int`, so the reference's
// signature does not unify with the target's under §5.1 and the slot must be
// REFUSED.
//
// RED on the base compiler: the base ACCEPTED this program (with the #2434
// zero-initialisation degradation warning) and printed `compiled`.
BEZEL_TEST(sema_builtin_class_parse_forms_function_type_10712,
           class_parse_reference_at_a_mismatched_function_slot_is_refused) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §2.5 (v0.361)
    auto r = runAot(kMismatchedFunctionSlot);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `f` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    // The §5.1 refusal stands ALONE: no `internal:` diagnostic may ride
    // along with it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "internal:"), 0);
}

// ROW 4 — `Guid.NewGuid` at the slot ITS formed type names: `() -> Guid`
// (stdlib §2.6 declares `NewGuid(): Guid` — no parameter at all). The
// reference is admitted there, and the call through it must MINT A NEW GUID.
//
// RED on the base compiler: the base ACCEPTED this program (with the #2434
// zero-initialisation degradation warning) and the call through the degraded
// local SEGFAULTED — no stdout at all, and the run's exit code 139.
BEZEL_TEST(sema_builtin_class_parse_forms_function_type_10712,
           guid_new_guid_reference_at_its_formed_type_slot_mints_a_new_guid) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §2.6 (v0.361)
    expectStdout(kNewGuidSlot, "False\n");
}
