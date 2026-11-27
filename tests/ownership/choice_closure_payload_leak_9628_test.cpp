// Regression test for issue #9628 — a capture-free lambda stored as a
// FUNCTION-TYPED payload of a value-like CHOICE leaked its 64-byte closure cell
// on every construction.
//
// THE DEFECT. `choice FC A(f: (int) -> int), B; end FC;`
//   `var ch := FC.A(lambda(t: int) => t + 1);`
// The §35.3 construction store of a payload argument is a BARE store, so the
// function-typed payload ALIASES the cell the lambda literal minted at rc = 1
// (§28.9: a function value's closure object is runtime-managed, and its
// reference is dropped exactly once). The +1 the producer minted therefore
// belongs to the local holding the constructed value. Nothing released it: the
// value-like choice scope-end release (#2115 / #6170) covers `string` payloads
// only, and the closure release of #8964 covers record components only.
// MEASURED on r30-c1 @ 4ea592799 with `bezelc --sanitize=address`, 200
// constructions:
//
//   Direct leak of 12736 byte(s) in 199 object(s) allocated from: ... in main
//   SUMMARY: AddressSanitizer: 12736 byte(s) leaked in 199 allocation(s).
//
// (64 B per construction; the 200th is still reachable at exit.)
//
// THE FIX is deliberately narrow, because the only unsafe direction is an
// over-release. A `var` choice local whose initializer is a POSITIONAL
// construction in which EVERY function-typed payload argument is a CAPTURE-FREE
// lambda literal releases the active case's function-typed payload cell(s) at
// scope end (and on unwind), but only when a conservative escape walk proves
// the local never escapes (no copy, reassignment, return, by-value argument,
// capture, member access or `as`) and every `case` arm binding of its payload
// passes the closure escape rules. Everything else keeps leaking, as before.
//
// SPEC. §35.3 (choice construction), §28.9 (every runtime-managed value is
// discharged exactly once), §28.3 (the holder of the +1 reference discharges
// it), v0.360.
//
// ORACLE. `runAotChecked` — generated-code AddressSanitizer plus LeakSanitizer
// at exit; every row also asserts the program's own output. The rows LOOP 200x
// so the leak cannot hide under sanitizer noise. The two controls use the
// lenient oracle (ASan active, leak sentinel off): their shapes are declined on
// purpose and still leak, and what they pin is the ABSENCE of a
// use-after-free / double free.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void assertNoSanitizerError(const JitResult& r) {
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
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
    assertNoSanitizerError(r);
}

// THE REGRESSION ROW: the issue's own shape, amplified 200x. RED on the base
// (12736 B in 199 allocations), GREEN with the fix.
BEZEL_TEST(choice_closure_payload_leak_9628,
           issue_repro_200_iterations_reclaims_the_closure_cell) {
    const std::string src =
        "module P; "
        "public choice FC "
        "  A(f: (int) -> int), "
        "  B; "
        "end FC; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var ch := FC.A(lambda(t: int) => t + 1); "
        "      case ch of "
        "        A(g) => acc := acc + g(2), "
        "        _ => acc := acc "
        "      end case; "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "600\n");
}

// The UNWIND row: the release is registered on the exceptional exit too, once
// per exit. `Thrower` builds the choice, matches it, then throws; the caller
// catches 200 times. RED on the base (the cell leaks on BOTH exits), GREEN with
// the fix — and a release that ran on the unwind path AND the normal path would
// be a double free under ASan.
BEZEL_TEST(choice_closure_payload_leak_9628,
           release_runs_once_on_the_normal_and_the_unwind_exit) {
    const std::string src =
        "module P; "
        "public choice FC "
        "  A(f: (int) -> int), "
        "  B; "
        "end FC; "
        "public class Program "
        "  public static method Thrower(): int "
        "    var ch := FC.A(lambda(t: int) => t + 1); "
        "    var r := 0; "
        "    case ch of "
        "      A(g) => r := g(2), "
        "      _ => r := 0 "
        "    end case; "
        "    if r = 3 then "
        "      throw new Exception(\"x\"); "
        "    end if; "
        "    return r; "
        "  end Thrower; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    var caught := 0; "
        "    for var i in 0..<200 do "
        "      var ch := FC.A(lambda(t: int) => t + 1); "
        "      case ch of "
        "        A(g) => acc := acc + g(2), "
        "        _ => acc := acc "
        "      end case; "
        "      try "
        "        acc := acc + Thrower(); "
        "      catch "
        "        Exception => do caught := caught + 1; end, "
        "      end try; "
        "    end; "
        "    Console.WriteLine(acc); "
        "    Console.WriteLine(caught); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "600\n200\n");
}

// CONTROL 1 — a BORROWED closure argument. `f` owns its cell; the choice holds
// an alias and must NOT release it. A release keyed on "the payload is
// function-typed" alone (without the +1-producer proof) would free the cell
// twice (once for `f`'s own discharge, once for the choice). Green on the base;
// red under that wrong fix.
BEZEL_TEST(choice_closure_payload_leak_9628,
           control_borrowed_closure_argument_is_not_released_by_the_choice) {
    const std::string src =
        "module P; "
        "public choice FC "
        "  A(f: (int) -> int), "
        "  B; "
        "end FC; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var f := lambda(t: int) => t + 1; "
        "      var ch := FC.A(f); "
        "      case ch of "
        "        A(g) => acc := acc + g(2), "
        "        _ => acc := acc "
        "      end case; "
        "      acc := acc + f(1); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    const JitResult r = runAotCheckedLenient(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1000\n");
    assertNoSanitizerError(r);
}

// CONTROL 2 — a COPY of the local. `ch2` aliases `ch`'s payload cell, so the
// walk must treat the copy as an escape and arm NEITHER local (a release at
// each scope end would free the one cell twice). The declined shape keeps
// leaking, which is why this row uses the lenient oracle. Green on the base.
BEZEL_TEST(choice_closure_payload_leak_9628,
           control_copied_choice_local_is_not_released_twice) {
    const std::string src =
        "module P; "
        "public choice FC "
        "  A(f: (int) -> int), "
        "  B; "
        "end FC; "
        "public class Program "
        "  public static method Use(c: FC): int "
        "    case c of "
        "      A(g) => do return g(2); end, "
        "      _ => do return 0; end "
        "    end case; "
        "  end Use; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var ch := FC.A(lambda(t: int) => t + 1); "
        "      var ch2 := ch; "
        "      acc := acc + Use(ch2) + Use(ch); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    const JitResult r = runAotCheckedLenient(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1200\n");
    assertNoSanitizerError(r);
}

}  // namespace
