// fix #10682 (§9.1 / §9.3 / §22.6 / §22.7 / §7.4, v0.362): a COMBINED-FORM
// RECORD — a generated PRIMARY constructor beside a DECLARED body constructor
// — must run the §22.6 winner, and a §7.4-narrowed `int?` argument is an
// `int` argument, so the PRIMARY is exact at it and the DECLARED one only
// converts.
//
// THE SPEC, IN THE SENTENCES THAT DECIDE IT.
//
// §9.1 "Positional records": "For each positional record, the compiler
//   generates: A primary constructor whose parameters are the positional
//   fields, in declaration order." — a positional record HAS a primary
//   constructor.
// §9.3 "Combined form": "The auto-generated members are present and the body
//   adds further members", and the body's constructor conflict rule is
//   §22.6's OVERLOAD IDENTITY — "the body may not declare a constructor with
//   the same parameter list as the auto-generated primary constructor, in
//   §11.3's clash sense (§22.6's overload identity)". A rule that judges the
//   two against ONE overload identity ranks them by §22.6's pipeline, and
//   §22.6 ranks "constructors" (§22.7: "Multiple constructors are permitted").
// §22.6 *The argument's static type*: "**The argument's static type** is its
//   type at the call: a read of a binding §7.4 has narrowed non-null is of its
//   non-nullable type ... so ... `F(x: T)` beside `F(x: T?)` on a narrowed
//   `T?` argument selects `F(T)`."
// §7.4: the narrowing is established "from a declaration whose initializer is
//   such an `expr` — `var x: T? := expr;`" — so `var n: int? := 7;` is
//   narrowed non-null, while `var p: int? := null;` (a nullable initializer)
//   is NOT.
//
// So `new R(n)` with `n: int?` narrowed non-null is a call at `int`: the
// PRIMARY `(X: int)` is EXACT and the DECLARED `(x: int?)` needs the §5.1
// nullable widening, so the PRIMARY is the invoked constructor — and it
// receives the VALUE, not the `{i8 hasValue; int}` carrier the read loads.
//
// THE DEFECT (the RECORD half of #10672). Sema already ranked the record's
// candidate set correctly and PUBLISHED its answer
// (`SemaContext::setNewCtorSelection`, written by
// `ExprTC::resolvePrimaryBodyCtorOverload`, which runs for a LOCAL
// combined-form record too), but codegen's constructor SELECTOR
// (`Emitter::ctorForArgs`) consulted only `SemaContext::resolvedNewCtor` and
// re-derived the choice from the argument's DECLARED type — `int?` — so it
// picked the DECLARED `(x: int?)` constructor over the exact PRIMARY
// `(X: int)`. The class path was fixed by #10672 (the same published
// selection, consulted in the same selector); the record path reaches its
// own lowering path (`Emitter::buildRecordValue`) and was left behind. The
// selector now adopts sema's answer for a RECORD as well: a published
// `Primary` selection means no explicit constructor runs, and the record's
// §9.1 positional fast path — which stores each argument into its positional
// field — IS the generated primary.
//
// PRE-FIX MEASUREMENTS (base `r30-c1` @ `e1a7a4e7d`, `build/bezelc`):
//
//   row 1  the issue's own repro program: "1007\n1000\n"  (§22.6 requires
//          "7\n1000\n" — the DECLARED constructor ran for the narrowed
//          argument).
//   row 2  the generic record: "1007\n1000\n"  (requires "7\n1000\n").
//   row 3  the `with`-expression on the result: "1007\n9\n"  (requires
//          "7\n9\n").
//   row 4  the string-holding record: "hi!\n"  (requires "hi\n").
//
// The class twin of row 1 printed "5" (the PRIMARY) on the same base — the
// asymmetry #10672 left for the record half.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code, it printed EXACTLY the expected
// output, and neither AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The issue's own repro, verbatim in shape: a record with a generated
// PRIMARY constructor and a DECLARED body constructor, called with a
// §7.4-narrowed `int?` argument, and with an UN-narrowed one beside it.
constexpr const char* kRecordProgram =
    "module App; import System; "
    "public record R(X: int) "
    "  public constructor(x: int?) this((x ?? 0) + 1000); end constructor; "
    "end R; "
    "public class Program "
    "  public static method Main(): int "
    "    var nn: int? := 7; "
    "    var r := new R(nn); "
    "    Console.WriteLine(r.X); "
    "    var p: int? := null; "
    "    var r2 := new R(p); "
    "    Console.WriteLine(r2.X); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

} // namespace

// §22.6 *The argument's static type* (v0.362) over a RECORD's combined-form
// candidate set: `nn` is narrowed non-null by §7.4's declaration rule, so
// its static type at the call is `int` and the PRIMARY `(X: int)` is exact
// at it — the DECLARED `(x: int?)` only converts, so the PRIMARY runs and
// `r.X` is 7. `p` holds null, so it is NOT narrowed: its static type is
// still `int?`, which is exact at the DECLARED `(x: int?)` and does not
// reach `(X: int)` at all (§5.1 admits no narrowing), so the DECLARED
// constructor runs and `r2.X` is 1000.
//
// Pre-fix output: "1007\n1000\n" (the DECLARED constructor ran for the
// narrowed argument too).
BEZEL_TEST(codegen_record_primary_narrowed_arg_10682,
           narrowed_nullable_arg_selects_record_primary_ctor_spec_22_6) {
    auto r = runAot(kRecordProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n1000\n");
}

// The same rule over a GENERIC record (§14.1): the record is instantiated at
// `int`, so its generated primary's parameter is `(X: int)`, and the declared
// constructor's `(x: int?)` merely converts. The narrowed argument selects the
// primary; the null one selects the declared.
//
// The primary's formal was `T` here until #10786: a generic record's body
// constructor cannot chain `this((x ?? 0) + 1000)` to a primary whose formal
// is the open `T` — at the DECLARATION an `int` does not convert to `T`
// (§3.6 rule 2), so the chain reaches no constructor of the type but the one
// that contains it, and §12.8 refuses that self-chain at its declaration.
// The row keeps its §22.6 subject on the legal twin, whose primary's formal
// is `int` (so the chain's `int` argument reaches it); a generic record's
// primary over a substituted `T` is covered by #10786's own legal
// generic-record chain-to-the-primary row.
//
// Pre-fix output: "1007\n1000\n".
BEZEL_TEST(codegen_record_primary_narrowed_arg_10682,
           narrowed_nullable_arg_on_generic_record_selects_primary_spec_22_6_14_1) {
    auto r = runAot(
        "module App; import System; "
        "public record R<T>(X: int) "
        "  public constructor(x: int?) this((x ?? 0) + 1000); end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    var nn: int? := 7; "
        "    var r := new R<int>(nn); "
        "    Console.WriteLine(r.X); "
        "    var p: int? := null; "
        "    var r2 := new R<int>(p); "
        "    Console.WriteLine(r2.X); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n1000\n");
}

// §9.5's non-destructive update over the CONSTRUCTED value: the `with`
// expression copies the record's storage and replaces the named field, so
// the SOURCE's own construction still decides `X`. The source is built from
// the narrowed argument, so `X` is 7 and the overridden body field `Y` is 9.
//
// Pre-fix output: "1007\n9\n".
BEZEL_TEST(codegen_record_primary_narrowed_arg_10682,
           narrowed_nullable_arg_with_expression_on_result_spec_9_5) {
    auto r = runAot(
        "module App; import System; "
        "public record R(X: int) "
        "  public Y: int := 5; "
        "  public constructor(x: int?) this((x ?? 0) + 1000); end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    var nn: int? := 7; "
        "    var r := new R(nn) with(Y := 9); "
        "    Console.WriteLine(r.X); "
        "    Console.WriteLine(r.Y); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n9\n");
}

// §22.6 over a REFERENCE-typed argument, with the leak leg: a record holding
// a `string` is the shape where the §28.9 ownership machinery reads the
// construction's store site, so the row runs under ASan/LSan, 200 times, and
// asserts that LeakSanitizer counts nothing.
//
// `s` is narrowed non-null by §7.4's declaration rule, so its static type at
// the call is `string` and the PRIMARY `(S: string)` is exact at it — the
// DECLARED `(s: string?)` only converts — so the primary runs and the
// record holds the string the local named.
//
// Pre-fix output: "hi!\n" (the DECLARED constructor ran and appended "!").
BEZEL_TEST(codegen_record_primary_narrowed_arg_10682,
           narrowed_nullable_string_arg_selects_primary_no_leak_spec_22_6_9_7) {
    const JitResult r = runAotChecked(R"BZ(
module App; import System;
public record R(S: string)
  public constructor(s: string?) this((s ?? "none") + "!"); end constructor;
end R;
public class Program
  public static method Main(): int
    var last: string := "";
    for var i in 0..<200 do
      var s: string? := "hi";
      var r := new R(s);
      last := r.S;
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "hi\n");
    assertNoLeak(r);
}
