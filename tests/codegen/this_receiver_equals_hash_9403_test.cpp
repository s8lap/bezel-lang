// fix #9403 (spec §8.1 / §8.3 / §8.6 / §12.3, v0.360): the `this` receiver's
// STATIC type is recovered in the `Equals` / `GetHashCode` path.
//
// THE DEFECT (issue #9403, found while fixing #9369). `this.Equals(this)` and
// `this.GetHashCode()` — the QUALIFIED spellings, on the implicit `this`
// receiver — compiled, RAN, and answered a WRONG VALUE, with only the generic
// `internal:` #2491 note ("return-value expression failed to lower to a
// value (degraded to a zero/null return value)"):
//
//     s_this_equals_hash.bzl:2:30: warning: internal: return-value expression
//         failed to lower to a value (degraded to a zero/null return value) — #2491
//     s_this_equals_hash.bzl:3:29: warning: internal: return-value expression
//         failed to lower to a value (degraded to a zero/null return value) — #2491
//     False
//     0
//     M.K
//
// `this.Equals(this)` answered `False` — an object does not equal itself — and
// `this.GetHashCode()` answered `0`, the zero-fallback of the degraded call
// rather than a computed hash. `this.ToString()` was correct (`M.K`).
//
// THE ROOT CAUSE. `this` / `base` carry NO sema exprType (sema leaves them
// unresolved — ExprTypecheck_Exprs.cpp's "Slice 3b"), so the `Equals` /
// `GetHashCode` interception read `ctx_.exprType(*ma->target)`, got null, and
// EVERY receiver-kind predicate below it (`isObjectRecv` / `isIfaceRecv` /
// `isNamedClassRecv`) was false: the call was NEVER lowered and the generic
// zero-init fallback took over. The `ToString` sibling already recovered the
// type (fix #8127's `thisReceiverTypeRef`), and the BARE `Equals(this)` /
// `GetHashCode()` spellings work because #9369's `tryLowerRootObjectBareCall`
// lowers on `currentThis_` without consulting `exprType`.
//
// WHAT §8.3 (v0.359) REQUIRES, per type kind:
//
//   | Type kind | Default `Equals`   | Default `GetHashCode`   |
//   | Class     | Reference equality  | Identity-based           |
//   | Record    | Field-by-field      | Hash of the fields      |
//   | Choice    | §35.7 case+payload  | §35.7 case+payload       |
//
// so `this.Equals(this)` is `True` for every kind, and `this.Equals(other)` is
// `True` exactly for an `other` that EQUALS the receiver (the same instance
// for a class — §8.3's class row is REFERENCE equality; an equal-valued record
// or choice for the value kinds).
//
// THE ROWS. One program, three kinds, three rows each (the issue's row set):
// `this.Equals(this)`, `this.Equals(other)`, and
// `this.GetHashCode() = other.GetHashCode()` for EQUAL values — plus the
// NEGATIVE companion of each `Equals` row (an `other` that does NOT equal the
// receiver → `False`), because a row whose body is a constant cannot see a fix
// that misreads its arguments.
//
// The class's hash row has a second, DISCRIMINATING form: two DISTINCT
// instances have DISTINCT identity hashes (§8.3's identity-hash assignment —
// the runtime draws from a per-domain monotonic sequence; the same property
// `tests/codegen/assigned_identity_hash_2055_test.cpp`'s row (c) pins). On the
// pre-fix tree both hashes were the degraded `0`, so that row answered `True`
// there and `False` here.
//
// ⚠ WHY THE LOOP IS 200×: a leak repro that runs ONCE can hide under the
// sanitizer's noise (the leak-checking rule: loop 50–500×), so the loop is
// what makes `assertNoLeak` a fact about these calls rather than about one
// lucky allocation. The loop ACCUMULATES a score (9 booleans × 200), so every
// call's answer is consumed rather than dropped.
//
// ORACLE. `runAotChecked` — the AOT path WITH the generated-code sanitizer,
// exactly as the sibling #9369 row does — so `assertNoLeak` sees the
// program's own allocations. The row fails loudly if the sanitizer leg was
// SKIPPED (a toolchain skip must never read as a pass).
//
// FAILS-WITHOUT: the pre-fix tree answers `False` for every `this.Equals`
// row (the degraded call) and `True` for the distinct-instances hash row (0 =
// 0), so the printed lines differ from the expected ones and the score is 0
// rather than 1800.
//
// THE SECOND ROW — NO `internal:` NOTE. The AOT harness DISCARDS the
// compiler's stderr on a successful compile (aot_support.hpp: "the captured
// compiler stderr is DISCARDED on CompileOutcome::Ok"), so the warning's
// ABSENCE is not observable through `runAot` at all — asserting it there
// would be the vacuous shape #3138 names. `emitAndVerify` (the codegen's own
// `emitModule`, the very call the driver makes) keeps the diagnostics, so the
// absence of the #2491 note is asserted there. The assertion is NOT vacuous:
// on the pre-fix tree the note IS emitted (three of them per program).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::emitAndVerify;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// THE PROGRAM. Three kinds × the issue's rows, plus the negative companion of
// each `Equals` row, plus the 200-iteration leak loop.
//
//   class  K    — §8.3's class row: REFERENCE equality, IDENTITY hash.
//   record R    — §8.3's record row: field-by-field equality, field hash.
//   choice Ch   — §35.7's choice row: same case + same payload.
//
// `other` for the class is the SAME instance in the "same" column (the only
// `other` a class EQUALS, §8.3) and a DISTINCT instance in the "other"
// column; for the record and the choice it is an equal-valued / a
// different-valued instance.
const char* kMatrix =
    "module M; "
    "class K "
    "  public method SelfEq(): bool => this.Equals(this); "
    "  public method OtherEq(other: K): bool => this.Equals(other); "
    "  public method HashEq(other: K): bool "
    "    => this.GetHashCode() = other.GetHashCode(); "
    "end K; "
    "record R(v: int) "
    "  public method SelfEq(): bool => this.Equals(this); "
    "  public method OtherEq(other: R): bool => this.Equals(other); "
    "  public method HashEq(other: R): bool "
    "    => this.GetHashCode() = other.GetHashCode(); "
    "end R; "
    "choice Ch One(v: int), Two; "
    "  public method SelfEq(): bool => this.Equals(this); "
    "  public method OtherEq(other: Ch): bool => this.Equals(other); "
    "  public method HashEq(other: Ch): bool "
    "    => this.GetHashCode() = other.GetHashCode(); "
    "end Ch; "
    "class Program "
    "  public static method Main(): int "
    "    var k := new K(); "
    "    var k2 := new K(); "
    "    var r := new R(5); "
    "    var r2 := new R(5); "
    "    var r3 := new R(6); "
    "    var ch := Ch.One(1); "
    "    var ch2 := Ch.One(1); "
    "    var ch3 := Ch.Two; "
    "    Console.WriteLine(\"class self=\" + k.SelfEq().ToString() "
    "      + \" same=\" + k.OtherEq(k).ToString() "
    "      + \" other=\" + k.OtherEq(k2).ToString() "
    "      + \" hash=\" + k.HashEq(k).ToString() "
    "      + \" hashOther=\" + k.HashEq(k2).ToString()); "
    "    Console.WriteLine(\"record self=\" + r.SelfEq().ToString() "
    "      + \" equal=\" + r.OtherEq(r2).ToString() "
    "      + \" other=\" + r.OtherEq(r3).ToString() "
    "      + \" hash=\" + r.HashEq(r2).ToString()); "
    "    Console.WriteLine(\"choice self=\" + ch.SelfEq().ToString() "
    "      + \" equal=\" + ch.OtherEq(ch2).ToString() "
    "      + \" other=\" + ch.OtherEq(ch3).ToString() "
    "      + \" hash=\" + ch.HashEq(ch2).ToString()); "
    "    var score := 0; "
    "    for var i in 0..<200 do "
    "      if k.SelfEq() then score := score + 1; end if; "
    "      if k.OtherEq(k) then score := score + 1; end if; "
    "      if k.HashEq(k) then score := score + 1; end if; "
    "      if r.SelfEq() then score := score + 1; end if; "
    "      if r.OtherEq(r2) then score := score + 1; end if; "
    "      if r.HashEq(r2) then score := score + 1; end if; "
    "      if ch.SelfEq() then score := score + 1; end if; "
    "      if ch.OtherEq(ch2) then score := score + 1; end if; "
    "      if ch.HashEq(ch2) then score := score + 1; end if; "
    "    end for; "
    "    Console.WriteLine(\"score=\" + score.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// The expected output, line for line (§8.3's class row, §8.3's record row,
// §35.7's choice row), with the 200×9 loop's score.
const char* kExpected =
    "class self=True same=True other=False hash=True hashOther=False\n"
    "record self=True equal=True other=False hash=True\n"
    "choice self=True equal=True other=False hash=True\n"
    "score=1800\n";

}  // namespace

// ===========================================================================
// THE PIN: the `this`-qualified `Equals` / `GetHashCode` answer §8.3's
// values, for a class, a record and a choice, and the 200-iteration loop
// leaks nothing.
//
// FAILS-WITHOUT: the pre-fix tree prints "class self=False same=False other=
// False hash=False hashOther=False" / "record self=False equal=False other=
// False hash=False" / "choice self=False equal=False other=False hash=False"
// and "score=0" — every `this.`-qualified call degraded to the zero-init
// fallback (the `=` over two degraded operands degraded too, so even the hash
// rows answered False).
// PASSES-WITH: the expected lines above, exit 0, no leak.
// ===========================================================================
BEZEL_TEST(this_receiver_equals_hash_9403,
           this_receiver_equals_and_gethashcode_answer_the_spec_values_200x) {
    auto r = runAotChecked(kMatrix);
    expectClean(r, 0, kExpected);
}

// ===========================================================================
// NO `internal:` DEGRADE NOTE. The #2491 note ("return-value expression failed
// to lower to a value (degraded to a zero/null return value)") is what the
// pre-fix tree emitted for every degraded `this.`-qualified call; the fixed
// tree emits none.
//
// `emitAndVerify` is the codegen's own `emitModule` — the very call the
// driver makes — so the diagnostics it keeps are the compiler's own. The AOT
// harness cannot be used here: it DISCARDS the compiler's stderr on a
// successful compile, so an absence assertion through it would be vacuous.
//
// FAILS-WITHOUT: the pre-fix tree emits one #2491 note per degraded call
// (the `Equals` / `GetHashCode` returns and the loop's own).
// PASSES-WITH: no diagnostic at all.
// ===========================================================================
BEZEL_TEST(this_receiver_equals_hash_9403,
           this_receiver_equals_and_gethashcode_emit_no_internal_degrade_note) {
    auto r = emitAndVerify(kMatrix);
    BEZEL_EXPECT_TRUE(r.lowered);
    std::string notes;
    for (const auto& d : r.diagnostics.diagnostics()) {
        notes += d.message;
        notes += '\n';
    }
    BEZEL_EXPECT_TRUE(notes.find("internal:") == std::string::npos);
}

// ===========================================================================
// THE CRASH SHAPE the same missing recovery carried.
//
// A record that lists `IEquatable<Self>`: its `Equals` resolves to the
// INTERFACE's abstract member (the record's own `Equals(T)` is not a sema
// member — #5068's own note), and the value-semantics dispatch's "any
// resolved MethodSymbol" gate needs the RECEIVER's type to recognise that
// witness (#5068's own fix). On the pre-fix tree the `this` receiver's
// missing type left the gate unable to recognise it, so the call fell to the
// ms-driven path against an abstract interface member over a record-VALUE
// receiver and the program SEGFAULTED (rc=139) — it did not merely answer
// wrongly.
//
// (The record's `this.ToString()` — the same missing recovery, one arm over —
// is NOT pinned here: that arm mints a fresh +1 string whose consumer
// classifies it by the receiver's sema type, so recovering the type there
// without recovering it in the consumer's classification would LEAK the
// string. That half is a separate defect, filed alongside this fix.)
//
// FAILS-WITHOUT: the pre-fix tree SEGFAULTS (rc=139), so `r.ran` is false.
// PASSES-WITH: "eq=True", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(this_receiver_equals_hash_9403,
           this_receiver_on_a_value_kind_does_not_crash_the_program) {
    const std::string src =
        "module M; "
        "record R(v: int): IEquatable<R> "
        "  public method SelfEq(): bool => this.Equals(this); "
        "end R; "
        "class Program "
        "  public static method Main(): int "
        "    var r := new R(5); "
        "    Console.WriteLine(\"eq=\" + r.SelfEq().ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    auto r = runAotChecked(src);
    expectClean(r, 0, "eq=True\n");
}
