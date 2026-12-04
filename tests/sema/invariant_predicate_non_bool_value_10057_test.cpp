// fix #10057 — an `invariant(E);` class member's PREDICATE was never
// type-checked, so a non-bool predicate (an `int`, a `string`, a class, a
// nullable class, a record, a type parameter, a unit-returning call) PASSED
// sema and reached the back end.
//
// THE GOVERNING RULES.
//
//   Spec §22.16 (v0.361), "Contract clauses": "Each clause's expression is of
//   type `bool`", and, under "Clause typing: `bool`, pure, borrow-only": "The
//   expression must be of type `bool` (§4.1 — no truthiness)".
//
//   Spec §22.16 (v0.361), "Class invariants": "An invariant member
//   (`invariant(E);`) declares a predicate over the instance's state, CHECKED
//   UNDER THIS SECTION'S CLAUSE RULES in the context of the declaring class
//   (its `private` fields readable; `old` and `result` rejected)." — so the
//   invariant member is a §22.16 CLAUSE and its predicate must be `bool`
//   exactly as a `requires`/`ensures` clause's expression must be.
//
//   Spec §4.1 (v0.361), "`bool`": "Two values: `true` and `false`. No
//   implicit conversion to or from any other type." — so a class, a record,
//   an `int`, a `string`, a type parameter or a unit is exactly as not-a-
//   `bool` as anything else, and no conversion would make one of them a
//   `bool`.
//
// MEASURED on this lane's base (r30-c1 @ fef0b424b), before the fix: every
// program below COMPILED (no diagnostic at all) — and in checked-contracts
// mode (§22.16's enforcement mode, `--checked-contracts`) the back end then
// branched on the predicate's value:
//
//   * an `int` predicate: the clause lowered to `br i32 %inv.fail, label
//     %inv.throw, label %inv.cont` — IR the LLVM verifier rejects ("Branch
//     condition is not 'i1' type!") — and the compile ABORTED with "bezelc:
//     codegen error: IR verification failed (malformed IR emitted)".
//
//   * a CLASS / NULLABLE CLASS / RECORD / `string` predicate: the back end
//     SEGFAULTED (exit 139) in `llvm::Constant::getAllOnesValue` — the
//     clause lowering's `CreateNot` on a non-integral value.
//
//   * a TYPE PARAMETER and a UNIT-RETURNING CALL: the same — admitted, then
//     broken in the back end.
//
// THE CAUSE. The `ast::InvariantDecl` arm of `ExprTC::visitMember`
// (src/sema/ExprTypecheck.cpp) visited the predicate and compared its type
// with NOTHING: the arm's own comment claimed "the return type set to `bool`
// so the predicate must type-check to a bool", but the code never set it.
//
// THE FIX. The §22.16 clause gate is ONE helper — `ExprTC::checkClauseExprIsBool`
// — used by BOTH clause sites: the `requires`/`ensures` arm (whose diagnostic
// text is unchanged) and now the invariant member's predicate. So a non-bool
// invariant predicate is refused with EXACTLY ONE §22.16 diagnostic, reported
// at the predicate's own span, and a `bool` predicate is still admitted.
//
// RED WITHOUT THE FIX: on the base every program below compiles, so the
// §22.16 diagnostic these rows assert is absent AND the back end was
// reached — the rows fail. Each row asserts the EXACT diagnostic AND the
// line AND the column it is reported at — `failedAtCompileTimeWithRealLocation`
// alone would also pass on a crash's own backstop diagnostic, and it says
// nothing about the location — asserts that the diagnostic appears EXACTLY
// ONCE, and asserts that the back end was NOT reached ("IR verification
// failed", "compiler CRASHED" and "terminated by signal" all absent).

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;

namespace {

// The §22.16 diagnostic — the ONE a `requires`/`ensures` clause's non-bool
// expression already got, now also the one an invariant member's non-bool
// predicate gets. The `§` is spelled as an escape so the file's bytes do not
// depend on the encoding of the source file.
const char* kSec2216 = "\xC2\xA7""22.16";

// The message text, exactly as the shared gate reports it.
std::string invariantMessage() {
    return std::string("an invariant member's predicate must be `bool` (") +
           kSec2216 + ")";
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

// Is there a diagnostic reported AT `<line>:<col>` whose text contains
// `needle`?
//
// `runAot` packs the driver's whole captured stderr into ONE Diagnostic at
// `SourceLocation{}` (see tests/support/aot_support.hpp), so the location is
// read out of the TEXT: the driver's own `<path>:<line>:<col>: ` prefix.
// The scan is per line, so a diagnostic on ANOTHER line never answers for
// this one.
bool reportsAt(const JitResult& r, unsigned line, unsigned col,
               const std::string& needle) {
    const std::string prefix = ":" + std::to_string(line) + ":" +
                               std::to_string(col) + ":";
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = 0;
        while ((pos = d.message.find(prefix, pos)) != std::string::npos) {
            const std::size_t end = d.message.find('\n', pos);
            const std::string text =
                d.message.substr(pos, end == std::string::npos
                                          ? std::string::npos
                                          : end - pos);
            if (text.find(needle) != std::string::npos) return true;
            pos += prefix.size();
        }
    }
    return false;
}

// The shared expectation of the reject rows: the program is refused AT
// COMPILE TIME, with EXACTLY ONE §22.16 diagnostic, reported AT `line`:`col`.
//
// The negative assertions are the point of the row: on the base the program
// reached the back end, which either crashed the compiler or emitted IR the
// LLVM verifier rejects, so the diagnostic the row asserts was absent AND the
// back-end text was present. The fixed compiler reports the diagnostic and
// never reaches the verifier.
void expectInvariantRefused(const JitResult& r, unsigned line, unsigned col) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, invariantMessage().c_str()));
    BEZEL_EXPECT_TRUE(reportsAt(r, line, col, invariantMessage()));
    // EXACTLY ONE diagnostic: a second one at the same predicate would be a
    // cascade the §22.16 gate must not produce.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, invariantMessage().c_str()), 1);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
}

}  // namespace

// The issue's literal repro: an `int` field as the invariant member's
// predicate.
//
// §22.16 (v0.361): "The expression must be of type `bool` (§4.1 — no
// truthiness)." §4.1 (v0.361): "`bool` … No implicit conversion to or from
// any other type." An `int` is not a `bool` and no conversion makes it one.
//
// On the base this reached the back end and the verifier rejected the
// `br i32 %inv.fail` the invariant lowered to ("Branch condition is not 'i1'
// type!"), so the row is RED without the fix.
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           int_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public class C
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  invariant(_n);
  public method Get(): int => 1;
  public static method Main(): int
    var c := new C(1);
    return c.Get();
  end Main;
end C;
)bzl");
    // The rejection is reported at the predicate's `_n` — line 5, column 13
    // of the program above.
    expectInvariantRefused(r, 5u, 13u);
}

// A NULLABLE CLASS field as the predicate. On the base this reached the back
// end and SEGFAULTED in `llvm::Constant::getAllOnesValue` (the clause
// lowering's `CreateNot` on a class pointer).
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           nullable_class_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public class C
  private _s: StringBuilder?;
  public constructor(s: StringBuilder?) _s := s; end constructor;
  invariant(_s);
  public method Get(): int => 1;
  public static method Main(): int
    var c := new C(null);
    return c.Get();
  end Main;
end C;
)bzl");
    // The rejection is reported at the predicate's `_s` — line 5, column 13.
    expectInvariantRefused(r, 5u, 13u);
}

// A CLASS value as the predicate — the shape whose clause lowering crashed
// the back end outright.
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           class_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public class Holder
  public method Id(): int => 7;
end Holder;
public class C
  private _h: Holder;
  public constructor(h: Holder) _h := h; end constructor;
  invariant(_h);
  public method Get(): int => 1;
  public static method Main(): int
    var h := new Holder();
    var c := new C(h);
    return c.Get();
  end Main;
end C;
)bzl");
    // The rejection is reported at the predicate's `_h` — line 8, column 13.
    expectInvariantRefused(r, 8u, 13u);
}

// A RECORD value as the predicate. A record is a value type, so the clause
// would branch on a whole aggregate.
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           record_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public record Point
  public X: int;
  public Y: int; public constructor(X: int, Y: int) this.X := X; this.Y := Y; end constructor;
end Point;
public class C
  private _p: Point;
  public constructor(p: Point) _p := p; end constructor;
  invariant(_p);
  public method Get(): int => 1;
  public static method Main(): int
    var c := new C(new Point(1, 2));
    return c.Get();
  end Main;
end C;
)bzl");
    // The rejection is reported at the predicate's `_p` — line 9, column 13.
    expectInvariantRefused(r, 9u, 13u);
}

// A `string` as the predicate — a reference type like a class, so no
// conversion to `bool` exists (§4.1).
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           string_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public class C
  private _s: string;
  public constructor(s: string) _s := s; end constructor;
  invariant(_s);
  public method Get(): int => 1;
  public static method Main(): int
    var c := new C("x");
    return c.Get();
  end Main;
end C;
)bzl");
    // The rejection is reported at the predicate's `_s` — line 5, column 13.
    expectInvariantRefused(r, 5u, 13u);
}

// A TYPE PARAMETER as the predicate — a generic class's field of its own
// type parameter. §14.1's "Instantiation and its site" enumerates the rules
// that fire at an INSTANTIATION site, and §22.16's clause rule is not among
// them, so the rule fires where the predicate is written. This is the same
// reading #10037 took for a `requires`/`ensures` clause and #10026 took for
// the §21.2 condition gate.
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           type_parameter_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public class Box<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  invariant(_v);
  public method Get(): T => _v;
  public static method Main(): int
    var b := new Box<int>(1);
    return 0;
  end Main;
end Box;
)bzl");
    // The rejection is reported at the predicate's `_v` — line 5, column 13.
    expectInvariantRefused(r, 5u, 13u);
}

// A UNIT-RETURNING CALL as the predicate. A unit is not a `bool` either.
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           unit_call_predicate_in_invariant_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10057;
public class C
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public pure method DoIt(): ()
    return;
  end DoIt;
  invariant(DoIt());
  public method Get(): int => 1;
  public static method Main(): int
    var c := new C(1);
    return c.Get();
  end Main;
end C;
)bzl");
    // The rejection is reported at the predicate's `DoIt()` — line 8,
    // column 13.
    expectInvariantRefused(r, 8u, 13u);
}

// THE ADMITTING TWIN — a `bool` predicate in EVERY shape the rows above
// reject is still admitted, and the program still compiles and runs.
//
// This row is the suite's boundary control (lane contract §7): the corpus
// cannot express the 200-iteration leak check, and the row is RED under a
// plausible wrong fix — a predicate broad enough to refuse a `bool` predicate
// (one that reads the kind set instead of the type, or that forgets the
// `bool` early-return) would reject this program and this row would fail.
//
// It covers the shapes §22.16 admits: a `bool` FIELD as the predicate
// (`invariant(_b);`), a comparison over `this` (`invariant(this._n > 0);`)
// and a `bool`-returning PURE CALL (`invariant(IsOk());`).
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the 200 iterations each
// allocate a `Holder`, and a per-iteration leak would show up as 200 leaked
// allocations rather than hiding under the sanitizer's noise.
BEZEL_TEST(sema_invariant_predicate_non_bool_value_10057,
           bool_predicates_in_invariant_are_admitted_spec_22_16) {
    auto r = runAotChecked(R"bzl(module P10057;
public class Holder
  public method Id(): int => 7;
end Holder;
public class C
  private _n: int;
  private _b: bool;
  public constructor(n: int, b: bool) _n := n; _b := b; end constructor;
  public pure method IsOk(): bool => _n > 0;
  invariant(_b);
  invariant(this._n > 0);
  invariant(IsOk());
  public method Get(): int => _n;
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var h := new Holder();
      total := total + h.Id();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations × 7 (the `Holder`'s `Id`) = 1400.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1400\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
