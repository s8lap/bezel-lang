// Spec-derived regression test for issue #10719 — a §27.6 method reference
// to a CLASS-TYPED BUILT-IN member (`DateTime.Parse`) was REFUSED at a
// target whose RETURN slot takes the built-in's own result type in its
// NULLABLE form (`DateTime?`), where the identical lift of the SCALAR twin
// (`int.Parse` at `(string) -> int?`) and of a USER record (`Program.Make` at
// `(string) -> R?`) is ADMITTED.
//
// THE RULE. §5.1 *Implicit conversions* (v0.361) *Nullable conversions*:
// "For any type `T`, `T` implicitly converts to `T?`." §27.6 *Method
// references* (v0.361): "Where a slot needs a §5.1 conversion, formation
// synthesizes an adapter, and the adapter is the function value: its formed
// type is the target's." The RETURN slot is a by-value slot, so the
// formation bridges that lift, and the adapter is the function value the
// target names.
//
// THE DEFECT. A stdlib VALUE BUILTIN reaches a program in TWO spellings
// (fix #1463 / #8591 / #9811 / #10712):
//
//   (a) the DECLARATION-LESS Named an ANNOTATION resolves to — the value
//       builtins keep `declaration = nullptr` so `lowerNew()`'s gate fires;
//   (b) the Named carrying the built-in's synthetic `builtinClassSym` symbol
//       a built-in member read forms — `DateTime.Parse` forms
//       `(string) -> DateTime` (#10712).
//
// BOTH name ONE type. But `ExprTC::implicitlyConvertible` — the §5.1
// predicate the §27.6 formation-site check judges a reference's slots with —
// compared Named types by their DECLARATION POINTER, and its Named→Named arm
// requires BOTH declarations to be non-null: the annotation's is null, so the
// two spellings of one type never met and §5.1's nullable-conversion row was
// never reached for that pair. The formation was REFUSED: "the initializer
// for `f` has a type that is not implicitly convertible to the target type
// (§5.1)" — while the scalar twin and the user-record twin, whose two sides
// share ONE spelling each, were ADMITTED.
//
// THE FIX. The §5.1 predicate now reads the two spellings of a stdlib value
// builtin as the ONE type they name (`SemaContext::stdlibValueBuiltinHeadName`
// — the ONE reader, shared with codegen), so §5.1's nullable-conversion row
// applies across them; and codegen's slot classifier
// (`Emitter::classifyMethodRefSlot`) classifies that pair as a WRAP, so the
// formation-site adapter actually wraps the callee's bare value into the
// target's tagged `{i8 hasValue; T}` carrier. Without the wrap the thunk
// would return the BARE value against the carrier type — the value read back
// as a wrong representation.
//
// THE ROWS. Both rows are RED on the base compiler: the base REFUSES both
// programs at the initializer ("the initializer for `f` has a type that is
// not implicitly convertible to the target type (§5.1)"), so neither answer
// can be read at all.
//
// THE MIRRORS — the scalar twin (`int.Parse` at `(string) -> int?`), the
// user-record twin (`Program.Make` at `(string) -> R?`), the built-in's own
// nullable-returning member (`DateTime.ParseOrNull` at `(string) ->
// DateTime?`), and the built-in reference at its OWN result slot
// (`(string) -> DateTime`) — are NOT gtest rows: a row that is green on the
// base pins nothing (lane contract §7), so they are left as
// conformance-corpus candidates in the lane's probe directory (the harvest
// lane turns them into corpus cases).
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's repro shape: a class-typed built-in member reference formed at
// a local whose declared type is the target's, with the target's RETURN slot
// taking the built-in's own result type in its nullable form.
//
// stdlib §2.5 (v0.361) declares `public static method Parse(s: string):
// DateTime`, so the reference's FORMED TYPE is `(string) -> DateTime`
// (§27.6: "A reference's formed type is the callee's own signature read as a
// function type"), and the target's return slot `DateTime?` is that same
// type's nullable form — the §5.1 nullable-conversion row's own pair.
//
// The answer is the PARSED value: `DateTime.Parse("2020-01-02T03:04:05")`
// parses to that instant, so the call through the reference must print it
// (§8.5 renders a `DateTime` in its round-trip form).
const char kIssueRepro[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> DateTime? := DateTime.Parse;
    var x := f("2020-01-02T03:04:05");
    if x is not null then Console.WriteLine($"{x}"); end if;
    return 0;
  end Main;
end Program;
)bzl";

// The SECOND head of the same family (stdlib §2.6, v0.361): `public static
// method Parse(s: string): Guid` — the same two spellings of one built-in
// value head, and the same lift. The answer is the parsed GUID.
const char kGuidTwin[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> Guid? := Guid.Parse;
    var x := f("11111111-1111-1111-1111-111111111111");
    if x is not null then Console.WriteLine($"{x}"); end if;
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

// ── #10719: the §5.1 nullable lift of a built-in value head ───────────────

// ROW 1 — the issue's repro. A class-typed built-in member reference is
// ADMITTED at a target whose return slot takes the built-in's own result type
// in its nullable form (§5.1's nullable-conversion row, bridged at the
// formation site by §27.6), and the call through it answers the question it
// asks.
//
// RED on the base compiler: the base REFUSED this program with "the
// initializer for `f` has a type that is not implicitly convertible to the
// target type (§5.1)".
BEZEL_TEST(sema_builtin_value_head_nullable_lift_10719,
           builtin_class_reference_is_admitted_at_a_nullable_return_slot) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §2.5 (v0.361)
    expectStdout(kIssueRepro, "2020-01-02T03:04:05\n");
}

// ROW 2 — the same rule at the SECOND head of the family (stdlib §2.6's
// `Guid.Parse`): the two spellings of one built-in value head meet, so the
// lift is admitted there too.
//
// RED on the base compiler: the base REFUSED this program with "the
// initializer for `f` has a type that is not implicitly convertible to the
// target type (§5.1)".
BEZEL_TEST(sema_builtin_value_head_nullable_lift_10719,
           builtin_guid_reference_is_admitted_at_a_nullable_return_slot) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §2.6 (v0.361)
    expectStdout(kGuidTwin, "11111111-1111-1111-1111-111111111111\n");
}
