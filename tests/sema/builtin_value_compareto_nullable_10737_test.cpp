// Issue #10737 — a NULLABLE value argument is admitted at a BUILT-IN value
// method's non-nullable parameter (`d.CompareTo(x)` with `x: decimal?`); the
// user-method spelling of the same mistake is refused (§5.1, §7, v0.361).
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.361) ----------------------
//
// spec §7.1 (v0.361) *Nullability*: "The compiler enforces the distinction at
// every assignment, parameter pass, and return."
//
// spec §7.3 (v0.361) *Nullable value types*: "Assigning `null` to a
// non-nullable target is a compile error" and "`S?` converts to `T?` and never
// to `T`" — so a `decimal?` reaches a `decimal` parameter by NO conversion at
// all.
//
// spec §7.4 (v0.361) *Narrowing*: "a read of a binding §7.4 has narrowed
// non-null is of its non-nullable type" — so the NARROWED spelling of the
// same value is legal, and this fix must not refuse it.
//
// stdlib §2.8 (v0.361) `IComparable<T>`:
//
//   public interface IComparable<T>
//     method CompareTo(other: T): int;
//   end IComparable;
//
// and stdlib §9.1 / §9.2 / §9.3 / §9.5 / §2.6 declare the value built-ins
// that conform to it at their OWN type: "Int32: IComparable<int>", "Double:
// IComparable<double>", "Float: IComparable<float>", "Decimal:
// IComparable<decimal>", "Char: IComparable<char>", "Guid:
// IComparable<Guid>". stdlib §2.8 also records the INVARIANCE that makes the
// parameter non-nullable: "both interfaces are invariant (language spec
// §12.9), so no `IComparable<Object>`/`IEquatable<Object>` view of them
// exists" — there is no `IComparable<decimal?>` view of a `decimal`, so the
// `other` parameter can never be nullable.
//
// --- THE DEFECT (MEASURED on this lane's base, r30-c1) ---------------------
//
// The ONE built-in parameter table (`src/common/BuiltinRegistry.cpp`'s
// `kBuiltinParams`) carries, per DECLARED FORM, the parameter NAME (§22.5),
// the parameter TYPE (§5.1) and the parameter NULLABILITY (§7.3).  The §7
// nullability gate (`ExprTC::checkBuiltinNullableArgs` ->
// `common::builtinParamIsNonNullable`) and the §5.1 admission gate
// (`ExprTC::checkBuiltinCallAdmission` -> `common::builtinParamForms`) BOTH
// read that table.
//
// The table carried a row for `string.CompareTo` (stdlib §9.6) and for the
// §2.5 temporal records (`DateTime.CompareTo`, `TimeSpan.CompareTo`,
// `DateOnly.CompareTo`, `TimeOnly.CompareTo` — fix #7692), but NONE for the
// other value built-ins.  So at those positions the built-in call path had NO
// opinion at all: the §7 gate had no declared position to claim and the §5.1
// gate had no declared FORM to admit against, and the whole §22.6 machinery
// stood down.  A nullable argument therefore reached the lowering:
//
//   var d: decimal := 2.5m;
//   var x: decimal? := decimal.ParseOrNull("1.5");
//   Console.WriteLine(d.CompareTo(x));      -> COMPILED, no diagnostic
//
// The USER-method spelling of the same mistake IS refused ("the argument `x`
// to call to `Take` is nullable but the target type is non-nullable (§7)"),
// so two spellings of one rule disagreed.
//
// --- THE FIX ----------------------------------------------------------------
//
// The table now carries a row for every value built-in's
// `IComparable<Self>.CompareTo(other: Self): int` — the NULLABILITY of the
// position (the §7 gate's column) and the parameter NAME (§22.5's column).
// The parameter TYPE column stays `kBPTAny` (the table's fail-safe direction:
// "a position with NO type opinion costs a rejection that does not fire, never
// a false one"): the §5.1 type question at these positions is a separate and
// much larger change, and it FLIPS existing rows (`ci.CompareTo(9)` and
// `cd.CompareTo(1.5)` are pinned by tests/codegen/box_decimal_2793_test.cpp),
// so it is reported to the coordinator rather than carried here.
//
// --- THE ROWS ---------------------------------------------------------------
//
// The three REJECT rows are RED on the base: the base ACCEPTS every one of
// them (no diagnostic at all).  The two BOUNDARY CONTROL rows are green on
// both arms — they assert the behaviour that must NOT change, and each is
// named in the commit body with the wrong fix it would catch.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A program over the value built-ins.
std::string prog(const std::string& body) {
    return "module M; import System; "
           "public class Program "
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// A genuine compile-time rejection carrying `needle` in its message.  The
// oracle asks for the REFUSAL at a real source location, so a row is not
// green because the compiler crashed.
bool rejectsWith(const std::string& src, const char* needle) {
    auto r = runAot(src);
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    return diagnosticMessageContains(r, needle);
}

// The §7 house wording the built-in nullability gate draws ("the argument to
// `string.CompareTo` is nullable but the target type is non-nullable (§7)").
std::string nullableArgRefusal(const char* head) {
    return std::string("the argument to `") + head +
           ".CompareTo` is nullable but the target type is non-nullable "
           "(\xC2\xA7" "7)";
}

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
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// --- THE REJECT ROWS: a nullable argument at a non-nullable parameter ------

// The issue's own repro (stdlib §2.8's `CompareTo(other: T): int` at the
// `decimal` parameter of a `decimal` receiver).  §7.1: "The compiler enforces
// the distinction at every assignment, parameter pass, and return"; §7.3:
// "`S?` converts to `T?` and never to `T`".
BEZEL_TEST(builtin_value_compareto_nullable_10737,
           issue_repro_decimal_compareto_nullable_is_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog("    var d: decimal := 2.5m; "
             "    var x: decimal? := decimal.ParseOrNull(\"1.5\"); "
             "    Console.WriteLine(d.CompareTo(x));"),
        nullableArgRefusal("decimal").c_str()));
}

// The SAME defect at the §9.1 integer head: stdlib §9.1 declares
// `Int32: IComparable<int>`, so the parameter is an `int` and a `int?`
// reaches it by no conversion.
BEZEL_TEST(builtin_value_compareto_nullable_10737,
           int_compareto_nullable_is_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog("    var i: int := 5; "
             "    var x: int? := null; "
             "    Console.WriteLine(i.CompareTo(x));"),
        nullableArgRefusal("int").c_str()));
}

// The SAME defect at the §2.6 record head: stdlib §2.6 declares
// `Guid: IComparable<Guid>`, so the parameter is a `Guid` and a `Guid?`
// reaches it by no conversion.
BEZEL_TEST(builtin_value_compareto_nullable_10737,
           guid_compareto_nullable_is_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog("    var g: Guid := Guid.NewGuid(); "
             "    var x: Guid? := null; "
             "    Console.WriteLine(g.CompareTo(x));"),
        nullableArgRefusal("Guid").c_str()));
}

// --- THE BOUNDARY CONTROLS (green on both arms; named in the commit body) --

// CONTROL 1 — the LEGAL call must still compile and answer.  A fix that
// refused the `CompareTo` position outright (or that mistook the new row for
// a missing member) would refuse this program; the row asserts the printed
// value and the exit code over 200 rounds, so the leak oracle has something
// to observe.
BEZEL_TEST(builtin_value_compareto_nullable_10737,
           decimal_compareto_non_nullable_is_admitted) {
    auto r = runAot(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var d: decimal := 2.5m;
    var d2: decimal := 1.0m;
    var i := 0;
    while i < 200 do
      Console.WriteLine(d.CompareTo(d2));
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "1\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}

// CONTROL 2 — the §7.4-NARROWED spelling must still be admitted: "a read of
// a binding §7.4 has narrowed non-null is of its non-nullable type" (§7.4),
// so the narrowed read IS a `decimal` at the `decimal` parameter.  A fix that
// refused EVERY nullable argument at the position — ignoring the narrowing —
// would refuse this program; the §7 gate publishes the narrowed read for the
// payload extraction (fix #7621) and the call must still lower.
BEZEL_TEST(builtin_value_compareto_nullable_10737,
           decimal_compareto_narrowed_nullable_is_admitted) {
    auto r = runAot(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var d: decimal := 2.5m;
    var x: decimal? := decimal.ParseOrNull("1.5");
    var i := 0;
    while i < 200 do
      if x <> null then
        Console.WriteLine(d.CompareTo(x));
      end if;
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "1\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}
