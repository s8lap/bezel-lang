// Spec-derived regression test for issue #10710 — the CALL form of a
// CLASS-TYPED built-in `*ParseOrNull` (`DateTime.ParseOrNull(s)`,
// `Guid.ParseOrNull(s)`, `DateOnly.ParseOrNull(s)`, `TimeOnly.ParseOrNull(s)`)
// was left UNTYPED, so the slot's conversion check had NOTHING TO CONVERT: the
// call was admitted at EVERY slot, and the program compiled, ran, and printed a
// garbage value (or an empty one).
//
// THE RULE. stdlib §2.5 (v0.361) declares
//
//     public record DateTime: ...
//       public static method ParseOrNull(s: string): DateTime?;
//     public record DateOnly: ...
//       public static method ParseOrNull(s: string): DateOnly?;
//     public record TimeOnly: ...
//       public static method ParseOrNull(s: string): TimeOnly?;
//
// and stdlib §2.6 (v0.361) declares
//
//     public record Guid: ...
//       public static method ParseOrNull(s: string): Guid?;
//
// so the call's RESULT TYPE is the built-in's own NULLABLE form. §5.1 (v0.361)
// lists no conversion from `DateTime?` to `int` (nor to `DateOnly?`, `Guid?`
// or `TimeOnly?`), and §7.1 (v0.361) bars a nullable value at a non-nullable
// slot outright — so the mismatched slots must be REFUSED, and the slot the
// result type names (`DateTime?`) must be ADMITTED and must CARRY THE PARSED
// VALUE.
//
// This is the SAME rule the SCALAR twin already obeys (`int.ParseOrNull(s)`
// returns `int?`, stdlib §9.1; issue #10606): at an `int` slot the scalar
// twin is refused with §7's own sentence, and the class-typed family must
// agree with it.
//
// THE DEFECT. `ExprTC::typeCall`'s static-class arm (src/sema/ExprTypecheck_Calls.cpp)
// typed `DateTime.Now` / `DateTime.Parse` / `Guid.NewGuid` / … but had NO arm
// at all for `ParseOrNull` on any of the four heads — so the call carried NO
// result type. The §5.1 gate then had nothing to convert and fired for NO
// slot.
//
// THE FIX. The four heads' `ParseOrNull` arms type the call's result as the
// built-in's own NULLABLE form — the same synthetic-TypeSymbol spelling the
// #10693 reference arm uses (the spelling #9811 makes EQUAL to the
// annotation's — the two spell ONE type, so the slot check reads them as one).
//
// THE ROWS. All three are RED on the base compiler, each for the reason the
// defect has: ROW 1 was ACCEPTED at an `int` slot (and printed `1`); ROW 2
// compiled and printed an EMPTY value; ROW 3 was ACCEPTED at a non-nullable
// `DateTime` slot (and printed the parsed value through a slot §7 forbids).
//
// THE MIRRORS — the OTHER THREE heads (Guid / DateOnly / TimeOnly), the
// EXPLICITLY-TYPED nullable slot (which the base already admitted) and the
// SCALAR twin — are NOT gtest rows: a row that is green on the base pins
// nothing (lane contract §7), so they are left as conformance-corpus
// candidates in the lane's probe directory (the harvest lane turns them into
// corpus cases).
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

// ROW 1's program — the issue's repro (a): the class-typed `*ParseOrNull`
// call at a slot its result type does NOT name. The result type is
// `DateTime?`; §5.1 lists no conversion from `DateTime?` to `int`, so this
// must be REFUSED.
//
// On the base this program COMPILED, RAN, and printed `1` — the payload of
// the nullable carrier read as an `int`. No diagnostic, wrong value.
const char kMismatchedSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var x: int := DateTime.ParseOrNull("2020-01-02T03:04:05");
    Console.WriteLine(x);
    return 0;
  end Main;
end Program;
)bzl";

// ROW 2's program — the issue's repro (b): the same call in the VALUE
// POSITION, where the local's type is INFERRED from the call. The parsed
// value must reach the program.
//
// On the base this program compiled and printed `parsed ` — an EMPTY value,
// because the untype'd call left the local with no carrier type to read the
// parsed value out of.
const char kValuePosition[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var x := DateTime.ParseOrNull("2020-01-02T03:04:05");
    if x <> null then
      Console.WriteLine($"parsed {x}");
    end if;
    return 0;
  end Main;
end Program;
)bzl";

// ROW 3's program — the same call at a NON-NULLABLE slot of its own result
// type (`DateTime`, not `DateTime?`). §7.1 bars a nullable value at a
// non-nullable slot, and §5.1 lists no conversion from `DateTime?` to
// `DateTime`, so this must be REFUSED with §7's own sentence.
//
// On the base this program COMPILED, RAN, and printed the parsed value
// through a slot the spec forbids — the untype'd call left the slot's
// conversion check with nothing to convert. This row is the one that pins the
// behaviour flip: the program is admitted today and refused after the fix.
const char kNonNullableSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var x: DateTime := DateTime.ParseOrNull("2020-01-02T03:04:05");
    Console.WriteLine(x);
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

// ── #10710: a class-typed built-in `*ParseOrNull` CALL has the built-in's
// own NULLABLE result type, and the slot's conversion check has something to
// convert ──────────────────────────────────────────────────────────────────────

// ROW 1 — the issue's repro (a): the call at a slot its result type does NOT
// name. §5.1 lists no conversion from `DateTime?` to `int`, so this must be
// REFUSED with §5.1's own sentence.
//
// The diagnostic must not be DOUBLED by an `internal:` diagnostic: a refusal
// that also carried the degradation would report the defect twice.
//
// RED on the base compiler: the base ACCEPTED this program (no diagnostic at
// all) and printed `1` — the SILENT-ACCEPTANCE INVERSION.
BEZEL_TEST(sema_builtin_class_parse_or_null_call_result_type_10710,
           class_parse_or_null_call_at_a_mismatched_slot_is_refused) {
    // per §5.1 (v0.361) + §7.1 (v0.361) + stdlib §2.5 (v0.361)
    auto r = runAot(kMismatchedSlot);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `x` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    // The §5.1 refusal stands ALONE: no `internal:` diagnostic may ride
    // along with it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "internal:"), 0);
}

// ROW 2 — the issue's repro (b): the call in the VALUE POSITION. The local's
// type is inferred from the call, so the call's own result type is what the
// program reads — and the program must print the PARSED VALUE.
//
// RED on the base compiler: the base compiled this program and printed
// `parsed ` — an EMPTY value, because the untype'd call left the local with
// no carrier type to read the parsed value out of.
BEZEL_TEST(sema_builtin_class_parse_or_null_call_result_type_10710,
           class_parse_or_null_call_in_the_value_position_computes_the_parsed_value) {
    // per §5.1 (v0.361) + §7.1 (v0.361) + stdlib §2.5 (v0.361)
    expectStdout(kValuePosition, "parsed 2020-01-02T03:04:05\n");
}

// ROW 3 — the BOUNDARY: the same call at a NON-NULLABLE slot of its own
// result type. §7.1 bars the nullable value at the non-nullable slot, and
// §5.1 lists no conversion from `DateTime?` to `DateTime`, so this must be
// REFUSED with §7's own sentence — the same sentence the SCALAR twin
// (`int.ParseOrNull` at an `int` slot) already produces.
//
// RED on the base compiler: the base ACCEPTED this program and printed the
// parsed value through a slot §7 forbids.
BEZEL_TEST(sema_builtin_class_parse_or_null_call_result_type_10710,
           class_parse_or_null_call_at_a_non_nullable_slot_is_refused) {
    // per §7.1 (v0.361) + §5.1 (v0.361) + stdlib §2.5 (v0.361)
    auto r = runAot(kNonNullableSlot);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `x` is nullable but the target type is "
           "non-nullable (§7)"));
    // The §7 refusal stands ALONE: no `internal:` diagnostic may ride along
    // with it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "internal:"), 0);
}
