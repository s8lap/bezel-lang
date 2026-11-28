// fix #9523 (spec §8.1 / §8.3 / §7.5, v0.360): the `?.` (null-conditional)
// spelling of `Equals` / `GetHashCode` on a `this` receiver is lowered from the
// receiver's static type, as the `.` spelling already is (#9403).
//
// THE DEFECT. `this?.Equals(this)` and `this?.GetHashCode()` in a record, a
// choice, an enum or a class answered `null` with the generic `internal:` #2491
// note, while `this.Equals(this)` answered `True` (fixed by #9403). The two
// spellings name ONE member (§8.1 / §8.3), so they cannot disagree; the `?.`
// form differs only in that a NULL receiver answers `null` (§7.5). `this` is
// never null, so the `?.` value must equal the `.` value, lifted to `T?`.
//
// ROOT CAUSE. `this` carries no sema exprType, so the `?.` lowering in
// `lowerNullCondCall` (the `!ms` value-semantics block) found no receiver type
// and declined the call. #9403's `thisReceiverTypeRef` recovery is applied on
// the same condition here.
//
// THE ROWS. Four kinds × `this?.Equals(this)`, `this?.Equals(other)` (equal and
// distinct values), and `this?.GetHashCode()` (present). Each row is RED on the
// base (every answer is `null`, so the printed lines differ) and GREEN with
// the fix.
//
// ORACLE. `runAotChecked` (the generated-code sanitizer leg) for the value row;
// the 200-iteration loop row also asserts no leak, since the loop runs the
// `?.` value path 1600 times under LeakSanitizer.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The four kinds, each with the `?.` spellings under test. `ShowB` prints the
// `bool?` answer ("null" or "True"/"False"); `HasI` says whether the `int?`
// hash is present ("yes"/"no") — the hash VALUE is per-run for a class, so
// only presence is pinned.
const char* kProgram =
    "module M; "
    "record R(v: int) "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: R): bool? => this?.Equals(o); "
    "  public method Hash(): int? => this?.GetHashCode(); "
    "end R; "
    "choice Ch One(v: int), Two; "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: Ch): bool? => this?.Equals(o); "
    "  public method Hash(): int? => this?.GetHashCode(); "
    "end Ch; "
    "enum E A, B; "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: E): bool? => this?.Equals(o); "
    "  public method Hash(): int? => this?.GetHashCode(); "
    "end E; "
    "class K "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: K): bool? => this?.Equals(o); "
    "  public method Hash(): int? => this?.GetHashCode(); "
    "end K; "
    "class Program "
    "  static method ShowB(b: bool?): string "
    "    var s := \"null\"; "
    "    if b = null then s := \"null\"; else s := b.ToString(); end if; "
    "    return s; "
    "  end ShowB; "
    "  static method HasI(i: int?): string "
    "    if i = null then return \"no\"; end if; "
    "    return \"yes\"; "
    "  end HasI; "
    "  public static method Main(): int "
    "    var r := new R(5); "
    "    var r2 := new R(5); "
    "    var r3 := new R(6); "
    "    Console.WriteLine(\"rec self=\" + ShowB(r.SelfEq()) "
    "      + \" same=\" + ShowB(r.OtherEq(r2)) "
    "      + \" other=\" + ShowB(r.OtherEq(r3)) "
    "      + \" hash=\" + HasI(r.Hash())); "
    "    var c := Ch.One(1); "
    "    var c2 := Ch.One(1); "
    "    var c3 := Ch.Two; "
    "    Console.WriteLine(\"choice self=\" + ShowB(c.SelfEq()) "
    "      + \" same=\" + ShowB(c.OtherEq(c2)) "
    "      + \" other=\" + ShowB(c.OtherEq(c3)) "
    "      + \" hash=\" + HasI(c.Hash())); "
    "    var e := E.A; "
    "    Console.WriteLine(\"enum self=\" + ShowB(e.SelfEq()) "
    "      + \" same=\" + ShowB(e.OtherEq(E.A)) "
    "      + \" other=\" + ShowB(e.OtherEq(E.B)) "
    "      + \" hash=\" + HasI(e.Hash())); "
    "    var k := new K(); "
    "    var k2 := new K(); "
    "    Console.WriteLine(\"class self=\" + ShowB(k.SelfEq()) "
    "      + \" same=\" + ShowB(k.OtherEq(k)) "
    "      + \" other=\" + ShowB(k.OtherEq(k2)) "
    "      + \" hash=\" + HasI(k.Hash())); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

const char* kExpected =
    "rec self=True same=True other=False hash=yes\n"
    "choice self=True same=True other=False hash=yes\n"
    "enum self=True same=True other=False hash=yes\n"
    "class self=True same=True other=False hash=yes\n";

// The same four kinds, looped 200 times and accumulated, so every `?.` answer
// is consumed. Expected score: 200 iterations × 8 truthy answers = 1600.
const char* kLoop =
    "module M; "
    "record R(v: int) "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: R): bool? => this?.Equals(o); "
    "end R; "
    "choice Ch One(v: int), Two; "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: Ch): bool? => this?.Equals(o); "
    "end Ch; "
    "enum E A, B; "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: E): bool? => this?.Equals(o); "
    "end E; "
    "class K "
    "  public method SelfEq(): bool? => this?.Equals(this); "
    "  public method OtherEq(o: K): bool? => this?.Equals(o); "
    "end K; "
    "class Program "
    "  public static method Main(): int "
    "    var r := new R(5); "
    "    var r2 := new R(5); "
    "    var c := Ch.One(1); "
    "    var c2 := Ch.One(1); "
    "    var e := E.A; "
    "    var k := new K(); "
    "    var score := 0; "
    "    for var i in 0..<200 do "
    "      if (r.SelfEq() ?? false) then score := score + 1; end if; "
    "      if (r.OtherEq(r2) ?? false) then score := score + 1; end if; "
    "      if (c.SelfEq() ?? false) then score := score + 1; end if; "
    "      if (c.OtherEq(c2) ?? false) then score := score + 1; end if; "
    "      if (e.SelfEq() ?? false) then score := score + 1; end if; "
    "      if (e.OtherEq(E.A) ?? false) then score := score + 1; end if; "
    "      if (k.SelfEq() ?? false) then score := score + 1; end if; "
    "      if (k.OtherEq(k) ?? false) then score := score + 1; end if; "
    "    end for; "
    "    Console.WriteLine(\"score=\" + score.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// ===========================================================================
// THE PIN: `this?.Equals` / `this?.GetHashCode` answer the `.` spelling's
// values (§8.1 / §8.3), lifted to `T?`, for a record, a choice, an enum and a
// class.
//
// FAILS-WITHOUT: the pre-fix tree prints "null" for every `Equals` and "no"
// for every hash (the call degraded behind the #2491 note).
// PASSES-WITH: the expected four lines, exit 0, no leak.
// ===========================================================================
BEZEL_TEST(nullcond_this_receiver_equals_hash_9523,
           nullcond_this_equals_and_gethashcode_answer_the_dot_spelling_values) {
    auto r = runAotChecked(kProgram);
    expectClean(r, 0, kExpected);
}

// ===========================================================================
// THE LOOP. 200 iterations over the four kinds, the `?.` answers accumulated;
// no leak under the generated-code sanitizer.
//
// FAILS-WITHOUT: the pre-fix tree answers null for every call, so the score is
// 0 rather than 1600.
// PASSES-WITH: "score=1600", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(nullcond_this_receiver_equals_hash_9523,
           nullcond_this_equals_accumulates_200x_without_leak) {
    auto r = runAotChecked(kLoop);
    expectClean(r, 0, "score=1600\n");
}
