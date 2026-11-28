// Regression test for issue #9678 — the consume-site freeze (§28.3.9, v0.360)
// rejected an owner reassignment after the last read of a plain alias holder
// DECLARED INSIDE THE SAME LOOP BODY. The rejection was FALSE: the holder is a
// fresh binding on every iteration, so the loop's back edge reaches its
// re-declaration `var b := a;`, not a later use of the old `b`.
//
// THE DEFECT (MEASURED on the base r30-c1 @ 73c9111e9, `bezelc`):
//
//   var acc := 0;
//   var a := new Res();
//   for var j in 0..<3 do
//     var b := a;
//     acc := acc + b.N;
//     a := new Res();
//   end;
//
//   cannot consume `a` here: the borrow held by `b` is still live — its later
//   use would read freed memory (consume-site freeze, §28.3/§28.7/§30.14
//   v0.180)
//
// The `if`, `case`-statement and `case`-expression spellings of the body (the
// last two are walked since #9576) and the `while` spelling were rejected the
// same way.
//
// THE SPEC. §28.3.9 (v0.360) *The consume-site freeze*: "A borrow is *live*
// at a consume site when some path from the site reaches a later use of it".
// The path from the reassignment goes round the back edge to `var b := a;`
// — a NEW binding of the FRESH owner — and every later read is a read of
// that new borrow, so the borrow the consume site is about has no later use.
//
// WHAT STAYS REJECTED. The carve-out is structural and fails closed: the
// holder must be declared inside the body AND every read of it must be the
// base of a primitive-typed field projection (`b.N`), none inside a lambda,
// and the pre-scan must have met no node it does not walk. Anything that
// can carry the holder's borrow out of its iteration — an argument
// (`lst.Add(b)`), a copy into an outer binding, a closure over it stored
// outside the loop — keeps the loop back edge (the base rejected those
// through the same leg; #9485's reviews measured the UAF a carve-out that
// ignored them would admit). Two of those shapes are the suite's controls
// below; the rest, and the holder-declared-outside shape, are corpus
// candidates / pinned by closure_per_iteration_borrow_8988.
//
// ORACLE. `runAotChecked`: the program is compiled by the real AOT path with
// the AddressSanitizer pass over the generated module and LeakSanitizer at
// exit. The programs LOOP (200 iterations) and read the data (`acc`), so a
// per-iteration leak or a use-after-free of the displaced owner cannot hide.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

void expectConsumeSiteFreeze(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot consume `a` here"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "borrow held by `b`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "consume-site freeze"));
}

// The shared prelude: a class with an `int` field and a plain constructor.
constexpr const char* kPrelude =
    "module P; "
    "import System; "
    "public class Res "
    "  public N: int := 7; "
    "  public constructor() end constructor; "
    "end Res; ";

// A `for` loop of 200 iterations whose body is `inner`; `a` is the owner
// declared OUTSIDE the loop, `acc` sums the reads.
std::string forProgram(const std::string& inner) {
    return std::string(kPrelude) +
           "public class Program "
           "  public static method Main(): int "
           "    var acc := 0; "
           "    var a := new Res(); "
           "    for var j in 0..<200 do " +
           inner +
           "    end; "
           "    Console.WriteLine($\"{acc}\"); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ROW 1 — the issue's literal repro: the alias `b` is declared inside the body,
// its last read precedes the reassignment of the owner, the owner is declared
// outside the loop. RED on the base (the freeze rejects it, so the program
// never runs).
BEZEL_TEST(per_iteration_alias_freeze_9678,
           alias_declared_in_loop_body_last_read_before_owner_reassignment) {
    expectClean(runAotChecked(forProgram(
                    "      var b := a; "
                    "      acc := acc + b.N; "
                    "      a := new Res(); ")),
                0, "1400\n");
}

// ROW 2 — the `if` spelling: the alias, its read and the reassignment are all
// inside an `if` in the loop body.
BEZEL_TEST(per_iteration_alias_freeze_9678,
           alias_declared_in_if_in_loop_body_is_admitted) {
    expectClean(runAotChecked(forProgram(
                    "      if j >= 0 then "
                    "        var b := a; "
                    "        acc := acc + b.N; "
                    "        a := new Res(); "
                    "      end; ")),
                0, "1400\n");
}

// ROW 3 — the statement-`case` spelling (its arms are walked since #9576).
BEZEL_TEST(per_iteration_alias_freeze_9678,
           alias_declared_in_case_arm_in_loop_body_is_admitted) {
    expectClean(runAotChecked(forProgram(
                    "      case j of "
                    "        0 => do "
                    "          var b := a; "
                    "          acc := acc + b.N; "
                    "          a := new Res(); "
                    "        end, "
                    "        _ => do "
                    "          var b := a; "
                    "          acc := acc + b.N; "
                    "          a := new Res(); "
                    "        end "
                    "      end case; ")),
                0, "1400\n");
}

// ROW 4 — the expression-`case` spelling: the alias is read inside the arms of
// a `case` expression (walked since #9576), then the owner is reassigned.
BEZEL_TEST(per_iteration_alias_freeze_9678,
           alias_read_in_case_expression_arms_is_admitted) {
    expectClean(runAotChecked(forProgram(
                    "      var b := a; "
                    "      acc := acc + (case j of 0 => b.N, _ => b.N); "
                    "      a := new Res(); ")),
                0, "1400\n");
}

// ROW 5 — the `while` spelling (the loop back edge of a `while` body).
BEZEL_TEST(per_iteration_alias_freeze_9678,
           alias_declared_in_while_body_is_admitted) {
    const std::string src =
        std::string(kPrelude) +
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    var j := 0; "
        "    var a := new Res(); "
        "    while j < 200 do "
        "      var b := a; "
        "      acc := acc + b.N; "
        "      a := new Res(); "
        "      j := j + 1; "
        "    end; "
        "    Console.WriteLine($\"{acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1400\n");
}

// CONTROL 1 — the alias is passed to a call that stores it in an outer
// collection (`lst.Add(b)`): the borrow ESCAPES the iteration and is read after
// the loop, so the reassignment of the owner under it is a use-after-free. It
// is rejected on the base and must stay rejected. Green on the base; RED under
// the plausible wrong fix this commit names: skipping the back-edge leg for
// ANY holder declared in the loop body (which admits it and reads freed
// memory, ASan heap-use-after-free).
BEZEL_TEST(per_iteration_alias_freeze_9678,
           alias_stored_into_an_outer_collection_still_freezes_the_owner) {
    const std::string src =
        std::string(kPrelude) +
        "public class Program "
        "  public static method Main(): int "
        "    var a := new Res(); "
        "    var lst := new Array<Res>(); "
        "    for var j in 0..<3 do "
        "      var b := a; "
        "      lst.Add(b); "
        "      a := new Res(); "
        "    end; "
        "    Console.WriteLine($\"{lst[0].N}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectConsumeSiteFreeze(runAot(src));
}

// CONTROL 2 — a closure over the alias stored in an outer collection: the
// read `b.N` is inside a lambda body (a capture), which may be called after
// the loop. Same wrong fix as control 1; a fix that narrows only by the
// "primitive projection" shape but ignores the lambda depth is red here.
BEZEL_TEST(per_iteration_alias_freeze_9678,
           closure_over_the_alias_stored_outside_still_freezes_the_owner) {
    const std::string src =
        std::string(kPrelude) +
        "public class Program "
        "  public static method Main(): int "
        "    var a := new Res(); "
        "    var fs := new Array<() -> int>(); "
        "    for var j in 0..<3 do "
        "      var b := a; "
        "      fs.Add(lambda(): int => b.N); "
        "      a := new Res(); "
        "    end; "
        "    Console.WriteLine($\"{fs[0]()}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectConsumeSiteFreeze(runAot(src));
}
