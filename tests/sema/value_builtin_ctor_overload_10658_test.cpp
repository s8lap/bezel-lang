// fix #10658 (§22.6 *The argument's static type* / §22.6 *Overloading* /
// §5.1 / §7.4, v0.361): a LOCAL class's overloaded CONSTRUCTOR set whose
// formal is a stdlib VALUE BUILTIN (`TimeSpan`) misgraded its column.
//
// THE DEFECT (MEASURED on the base r30-c1 @ 32d2a9e58). A stdlib value
// builtin reaches a program in TWO spellings — the DECLARATION-LESS Named an
// ANNOTATION resolves to (#1463: the value builtins keep `declaration =
// nullptr` so `lowerNew()`'s gate fires) and the Named carrying the built-in's
// synthetic `builtinClassSym` symbol a built-in MEMBER READ forms (#10712:
// `TimeSpan.FromSeconds` forms `(double) -> TimeSpan`) — and BOTH name ONE
// type (#10719's `stdlibValueBuiltinHeadName`).
//
// The constructor grid did not know that, and the two symptoms follow:
//
//   * an EXACT non-null `TimeSpan` argument was REFUSED. The argument carries
//     the SYNTHETIC spelling and the formal the DECLARATION-LESS one, so
//     `typeRefEqual` (declaration-pointer identity) called them different
//     types, `implicitlyConvertible` saw no §5.1 conversion either (an
//     identity is not a conversion), and every candidate was inapplicable:
//       "no overload of `new TB` is applicable to these arguments; every
//        candidate would require a conversion that §5.1 does not admit as
//        implicit (§22.6)"
//     although `constructor(x: TimeSpan)` is EXACT for it (§22.6: "a read of
//     a binding §7.4 has narrowed non-null is of its non-nullable type ...
//     so a narrowed `d: Dog?` is exact at a `Dog` parameter").
//
//   * a §7.4-NARROWED `TimeSpan?` argument bound the FIRST-DECLARED candidate
//     — even a `string` one. The narrowed argument's type is the
//     DECLARATION-LESS spelling, which the grid's `judgeable` guard did not
//     admit (it admits a declaration-less Named only for a built-in EXCEPTION
//     class), so the WHOLE grid was `Undecidable`, NO candidate was selected,
//     sema published NO constructor for the `new` site, and codegen's
//     `ctorForArgs` proxy adopted the first-declared constructor. The choice
//     therefore DEPENDED ON DECLARATION ORDER: the `(x: TimeSpan?)` candidate
//     declared first printed `1`, the `(x: TimeSpan)` candidate declared
//     second printed `4`.
//
// THE FIX (one identity, one guard — no ranking of its own). The grid the
// METHOD path uses is this grid (`resolveOverload` serves both the call and
// the `new` sites), and the method path reached the RIGHT verdict for the
// `(TimeSpan?)` / `(TimeSpan)` pair through its own `certainCell` ladder
// (#6702). So the constructor site now grades the value-builtin column the
// way the method path grades it:
//
//   * `classifyArg` grades the two spellings of ONE value builtin as the
//     identity they are — EXACT at equal nullability, the §5.1 nullable lift
//     at `T` -> `T?`, and the §7 refusal at `T?` -> `T` (the same three
//     verdicts `implicitlyConvertible`'s #10719 arm already gives the pair);
//   * the grid's `judgeable` guard admits a stdlib value builtin, the way it
//     already admits a built-in exception class reference.
//
// The rows below are the FAIL-WITHOUT rows: on the pre-fix base the exact
// rows are REFUSED at compile time (the §22.6 diagnostic above) and the
// narrowed rows print the FIRST-DECLARED candidate's value (`1`), so every
// one of them fails there. The base-GREEN controls — the `int` pair, the
// `null` literal, the ambiguous pair and the unreachable pair — are the
// boundary rows that pin what the fix must NOT change.
//
// 200 rounds x 4 = 800; 800 mod 251 = 47.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The issue's OWN repro, verbatim (issue #10658).
const char* kIssueRepro = R"(
module App; import System;
public class TB
  public K: int;
  public constructor(x: string) K := 1; end constructor;
  public constructor(x: TimeSpan) K := x.Seconds; end constructor;
end TB;
public class Program
  public static method Main(): int
    var s := TimeSpan.FromSeconds(4);
    Console.WriteLine(new TB(s).K);
    return 0;
  end Main;
end Program;
)";

// A constructor set whose SECOND formal is the value builtin `H`, with the
// other candidate a `string` one — the issue's shape, parameterised by the
// head. `value` is the expression that produces an `H` value.
std::string ctorSet(const std::string& head, const std::string& value) {
    return "module App; import System;\n"
           "public class TB\n"
           "  public K: int;\n"
           "  public constructor(x: string) K := 1; end constructor;\n"
           "  public constructor(x: " + head + ") K := 4; end constructor;\n"
           "end TB;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var s := " + value + ";\n"
           "    Console.WriteLine(new TB(s).K);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The same constructor set, but with the NULLABLE candidate declared FIRST
// (the declaration order the defect made the choice depend on).
std::string nullableCtorSet(const std::string& head, const std::string& value,
                            bool nullableFirst) {
    const std::string nullable = "  public constructor(x: " + head +
                                 "?) K := 1; end constructor;\n";
    const std::string plain = "  public constructor(x: " + head +
                              ") K := 4; end constructor;\n";
    return "module App; import System;\n"
           "public class TB\n"
           "  public K: int;\n" +
           (nullableFirst ? nullable + plain : plain + nullable) +
           "end TB;\n"
           "public class Program\n"
           "  public static method Run(t: " + head +
           "?): int\n"
           "    if t is not null then\n"
           "      Console.WriteLine(new TB(t).K);\n"
           "    end if;\n"
           "    return 0;\n"
           "  end Run;\n"
           "  public static method Main(): int\n"
           "    var s := " + value + ";\n"
           "    return Run(s);\n"
           "  end Main;\n"
           "end Program;\n";
}

// A row that expects the program to COMPILE, RUN and print exactly `out`.
void expectStdout(const std::string& program, const std::string& out) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// A row that expects the program to be REFUSED with the named text, and NOT
// to run.
void expectRejected(const std::string& program, const std::string& needle) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, needle));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "compiler CRASHED"));
}

}  // namespace

// =====================================================================
// ROW 1 — THE ISSUE'S OWN REPRO. An exact `TimeSpan` argument is EXACT at
// `constructor(x: TimeSpan)`, so the value-builtin candidate is selected and
// the program prints `4`.
//
// Pre-fix: REFUSED — "no overload of `new TB` is applicable to these
//           arguments; every candidate would require a conversion that §5.1
//           does not admit as implicit (§22.6)".
// Post-fix: compiles, runs, prints 4.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           the_issue_repro_exact_timespan_argument_picks_the_timespan_ctor) {
    // per §22.6 (v0.361) *The argument's static type* + §5.1
    expectStdout(kIssueRepro, "4\n");
}

// =====================================================================
// ROW 2 — the same column, at the OTHER stdlib value builtins: `DateTime`
// and `Guid`. The head is not what is wrong; the SPELLING is.
//
// Pre-fix: both REFUSED with the §22.6 diagnostic.
// Post-fix: both print 4.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           a_datetime_argument_picks_the_datetime_constructor) {
    // per §22.6 (v0.361) *The argument's static type* + §5.1
    expectStdout(ctorSet("DateTime", "DateTime.FromTicks(4L)"), "4\n");
}

BEZEL_TEST(value_builtin_ctor_overload_10658,
           a_guid_argument_picks_the_guid_constructor) {
    // per §22.6 (v0.361) *The argument's static type* + §5.1
    expectStdout(ctorSet("Guid", "Guid.NewGuid()"), "4\n");
}

// =====================================================================
// ROW 3 — a USER RECORD as the second formal. The control the issue names:
// "an `int` / `int?` constructor pair and a `Dog` / `Dog?` constructor pair
// rank correctly" — a user record is one spelling, so it is the BOUNDARY of
// the fix (the value builtin is the only head with two spellings).
//
// Pre-fix: the user-record pair already ranked correctly (GREEN on both
//           arms) — it is the control that says the fix changed nothing
//           else.
// Post-fix: 4.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           control_a_user_record_argument_picks_the_record_constructor) {
    // per §22.6 (v0.361) *The argument's static type* + §5.1
    expectStdout(
        "module App; import System;\n"
        "public record Dog(Name: string);\n"
        "public class TB\n"
        "  public K: int;\n"
        "  public constructor(x: string) K := 1; end constructor;\n"
        "  public constructor(x: Dog) K := 4; end constructor;\n"
        "end TB;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d := new Dog(\"rex\");\n"
        "    Console.WriteLine(new TB(d).K);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "4\n");
}

// =====================================================================
// ROW 4 — CONTROL: an `int` pair, the issue's own control ("an `int` /
// `int?` constructor pair ... rank correctly"). GREEN on both arms — it is
// the boundary the fix must not move.
//
// Post-fix: 4.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           control_an_int_argument_picks_the_int_constructor) {
    // per §22.6 (v0.361) *The argument's static type* + §5.1
    expectStdout(ctorSet("int", "4"), "4\n");
}

// =====================================================================
// ROW 5 — a §7.4-NARROWED `TimeSpan?` argument binds the NON-NULLABLE
// candidate (§22.6 v0.361 *The argument's static type*: "a read of a binding
// §7.4 has narrowed non-null is of its non-nullable type"), and the choice
// does NOT depend on the declaration order.
//
// Pre-fix: prints `1` with the nullable candidate declared FIRST and `4`
//           with it declared SECOND — sema published no winner and codegen's
//           `ctorForArgs` proxy adopted the first-declared constructor.
// Post-fix: prints 4 in BOTH orders.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           a_narrowed_nullable_timespan_argument_picks_the_nonnullable_ctor) {
    // per §22.6 (v0.361) *The argument's static type* + §7.4
    expectStdout(nullableCtorSet("TimeSpan", "TimeSpan.FromSeconds(4)",
                                  /*nullableFirst=*/true),
                 "4\n");
    expectStdout(nullableCtorSet("TimeSpan", "TimeSpan.FromSeconds(4)",
                                  /*nullableFirst=*/false),
                 "4\n");
}

// =====================================================================
// ROW 6 — the same narrowed column at the other heads. `DateTime`, `Guid`
// and a USER RECORD all narrow the same way (§7.4).
//
// Pre-fix: `DateTime` and `Guid` print the first-declared candidate's value;
//         the user-record pair is GREEN on both arms (a user record has ONE
//         spelling, so the grid was decidable).
// Post-fix: all four print 4.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           a_narrowed_nullable_datetime_argument_picks_the_nonnullable_ctor) {
    // per §22.6 (v0.361) *The argument's static type* + §7.4
    expectStdout(nullableCtorSet("DateTime", "DateTime.FromTicks(4L)",
                                  /*nullableFirst=*/true),
                 "4\n");
}

BEZEL_TEST(value_builtin_ctor_overload_10658,
           a_narrowed_nullable_guid_argument_picks_the_nonnullable_ctor) {
    // per §22.6 (v0.361) *The argument's static type* + §7.4
    expectStdout(nullableCtorSet("Guid", "Guid.NewGuid()",
                                  /*nullableFirst=*/true),
                 "4\n");
}

BEZEL_TEST(value_builtin_ctor_overload_10658,
           control_a_narrowed_nullable_user_record_argument_picks_the_plain_ctor) {
    // per §22.6 (v0.361) *The argument's static type* + §7.4
    expectStdout(
        "module App; import System;\n"
        "public record Dog(Name: string);\n"
        "public class TB\n"
        "  public K: int;\n"
        "  public constructor(x: Dog?) K := 1; end constructor;\n"
        "  public constructor(x: Dog) K := 4; end constructor;\n"
        "end TB;\n"
        "public class Program\n"
        "  public static method Run(d: Dog?): int\n"
        "    if d is not null then\n"
        "      Console.WriteLine(new TB(d).K);\n"
        "    end if;\n"
        "    return 0;\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var x := new Dog(\"rex\");\n"
        "    return Run(x);\n"
        "  end Main;\n"
        "end Program;\n",
        "4\n");
}

// =====================================================================
// ROW 7 — the `null` LITERAL at a value-builtin pair. §22.6's null-literal
// rule (the #6157 regrade) admits `null` at every NULLABLE parameter, as a
// CONVERSION, and at no non-nullable one — so the nullable candidate is
// selected.
//
// GREEN on both arms: the control that says the fix changed nothing about
// the null column.
// Post-fix: 1.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           control_a_null_literal_argument_picks_the_nullable_constructor) {
    // per §22.6 (v0.361) + §7.4 (v0.340)
    expectStdout(
        "module App; import System;\n"
        "public class TB\n"
        "  public K: int;\n"
        "  public constructor(x: TimeSpan?) K := 1; end constructor;\n"
        "  public constructor(x: TimeSpan) K := 4; end constructor;\n"
        "end TB;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(new TB(null).K);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "1\n");
}

// =====================================================================
// ROW 8 — a value-builtin pair §22.6 cannot separate is STILL REFUSED, with
// §22.6's own ambiguity diagnostic. Two nullable value-builtin candidates and
// a `null` argument: both convert, so neither is better (§22.6: "the call is
// ambiguous and is a compile error").
//
// GREEN on both arms: the control that says the fix did not make the
// value-builtin column decide more than §22.6 decides.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           control_an_ambiguous_value_builtin_pair_is_still_refused) {
    // per §22.6 (v0.361) *Overloading*
    expectRejected(
        "module App; import System;\n"
        "public class TB\n"
        "  public K: int;\n"
        "  public constructor(x: TimeSpan?) K := 1; end constructor;\n"
        "  public constructor(x: DateTime?) K := 4; end constructor;\n"
        "end TB;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(new TB(null).K);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "ambiguous call to `new TB`: no overload is unambiguously better "
        "(§22.6)");
}

// =====================================================================
// ROW 9 — a value-builtin pair NO candidate of which applies is STILL
// REFUSED, with §22.6's own unreachable diagnostic — §5.1 admits no
// `string` -> `TimeSpan` conversion, and none the other way.
//
// GREEN on both arms: the control that says the fix did not widen the
// value-builtin column's reach.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           control_an_unreachable_value_builtin_pair_is_still_refused) {
    // per §22.6 (v0.361) *Overloading* + §5.1
    expectRejected(
        "module App; import System;\n"
        "public class TB\n"
        "  public K: int;\n"
        "  public constructor(x: TimeSpan) K := 1; end constructor;\n"
        "  public constructor(x: DateTime) K := 4; end constructor;\n"
        "end TB;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(new TB(\"abc\").K);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "no overload of `new TB` is applicable to these arguments; every "
        "candidate would require a conversion that §5.1 does not admit as "
        "implicit (§22.6)");
}

// =====================================================================
// ROW 10 — a RECORD's own constructor overload set, the issue's shape at a
// record (the fix is at the constructor grid, and a record's constructors
// are ranked by the same grid).
//
// Pre-fix: the record's set is REFUSED with the §22.6 diagnostic — the same
//           defect, at a record.
// Post-fix: the value-builtin constructor runs (the record's field says
//           which one).
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           a_record_constructor_overload_set_selects_the_value_builtin_ctor) {
    // per §22.6 (v0.361) *The argument's static type* + §9.2
    expectStdout(
        "module App; import System;\n"
        "public record Dog\n"
        "  public Name: string;\n"
        "  public constructor(x: string) Name := \"string-ctor\"; end constructor;\n"
        "  public constructor(x: TimeSpan) Name := \"timespan-ctor\"; end constructor;\n"
        "end Dog;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s := TimeSpan.FromSeconds(4);\n"
        "    Console.WriteLine(new Dog(s).Name);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "timespan-ctor\n");
}

// =====================================================================
// ROW 11 — the boundary control: the issue's own repro RUNS, over 200
// rounds, and is LEAK-FREE (the ASan leg). The row is the check a corpus
// case cannot express — the constructor that ran is the value-builtin one,
// and each round's instance is discharged.
//
// Pre-fix: the program is REFUSED at compile time, so the row fails on the
//           run assertions too.
// Post-fix: 200 rounds x 4 = 800; 800 mod 251 = 47.
// =====================================================================
BEZEL_TEST(value_builtin_ctor_overload_10658,
           the_value_builtin_column_runs_200_rounds_and_is_leak_free) {
    auto r = runAotChecked(R"(
module App; import System;
public class TB
  public K: int;
  public constructor(x: string) K := 1; end constructor;
  public constructor(x: TimeSpan) K := 4; end constructor;
end TB;
public class Program
  public static method Main(): int
    var s := TimeSpan.FromSeconds(4);
    var total := 0;
    for var round in 0..<200 do
      using var t := new TB(s);
      total := total + t.K;
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
    BEZEL_EXPECT_EQ(r.exitCode, 47);
    assertNoLeak(r);
}
