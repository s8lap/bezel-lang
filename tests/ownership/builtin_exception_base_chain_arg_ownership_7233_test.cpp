// Spec-derived regression test for the OWNERSHIP of a built-in exception's
// construction arguments at the `base(...)` chain site.
//
// spec §22.5 "Optional parameters and named arguments" — *Evaluation order*
// (v0.377);
// spec §37.6 "Unbound owned temporaries" (v0.377);
// spec §36.1 "Ownership and disposal" (v0.377);
// spec §37.8 "Runtime-managed values" (v0.377);
// spec §31.4 "Standard exception types" (v0.377).
//
// THE SUBJECT. The arguments of a construction are OWNED values (§37.6): a
// fresh owned temporary produced in argument position is owned by nobody after
// the construction, and §36.1's exception-path paragraph says every
// already-produced, not-yet-consumed unbound owned temporary is disposed
// during unwinding. So an argument that THROWS after an earlier one was
// evaluated must release the earlier one.
//
// THE DEFECT. The `base(...)` chain call into a BUILT-IN exception released
// NEITHER: the fresh owned cause argument (`base(cause := s.FreshCause(), …)`)
// was owned by NOBODY after the §31.4 snapshot ("The cause instance is never
// retained"), so it leaked — once per construction.
//
// MEASURED on the base of this fix (r49-m72-7233-r2 @ ac9ad0e16, `build/
// bezelc --sanitize=address`, AOT, 200 iterations):
//
//   base(cause := s.FreshCause(), message := "m")
//     -> "Direct leak of 14400 byte(s) in 200 object(s)" — the fresh cause,
//        72 bytes per construction, owned by nobody.
//
// and the THROW leg — the earlier argument is released when a LATER argument
// throws:
//
//   base(cause := s.FreshCause(), message := s.Boom())   (s.Boom throws)
//     -> "Direct leak of 360 byte(s) in 5 object(s)" on the base of this fix
//        (the base evaluated the arguments in PARAMETER order, so the cause
//        ran only after the throwing argument — the leak appears as soon as
//        the order is the §22.5 one, and the fix closes it).
//
// THE FIX. The chain site registers its FRESH OWNED CLASS ARGUMENT TEMPORARIES
// on the scope's disposal channel — the SAME pair
// (`isFreshOwnedClassArgProducer` / `registerFreshOwnedClassArgTemp`) the
// `new` site's `buildOrderedArgs` and the USER-base chain site read — so the
// value is released exactly once on the normal edge, and released on the
// UNWIND edge when a later argument throws.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED code and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program), so a 72 B/construction leak cannot hide under the sanitizer's
// noise.
//
// ROWS.
//   Row 1 — the POSITIONAL chain: a fresh owned cause argument is released.
//           RED on the base (14400 B / 200 allocations).
//   Row 2 — the NAMED chain in declaration order: the same.
//           RED on the base (14400 B / 200 allocations).
//   Row 3 — the REORDERED named chain: the same, and the arguments run in
//           the order they are WRITTEN (§22.5).
//           RED on the base (the trace was `1`, not `2`, and the leak).
//   Row 4 — the `new` site of the SAME constructor: a reordered named
//           construction releases its fresh cause.
//           RED on the base (14400 B / 200 allocations).
//   Row 5 — the REORDERED named chain whose LATER argument throws: the
//           earlier fresh owned cause is released on the unwind edge.
//           RED on the base (the trace was `1`, not `2`).

#include <cstdio>
#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §37.8 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The `Src` helper. `FirstOrder` records the order the chain site's arguments
// ran in, over the FIRST construction only: `1` = the message argument ran
// first, `2` = the cause argument ran first. The message is a LITERAL, so the
// §31.4 Message slot holds an immortal sentinel and the row measures the
// CAUSE's ownership and nothing else.
std::string srcClass() {
    return "public class Src\n"
           "  public Order: int := 0;\n"
           "  public FirstOrder: int := 0;\n"
           "  public method NoteOrder(which: int)\n"
           "    if FirstOrder = 0 then\n"
           "      if Order = 0 then Order := which; end if;\n"
           "      FirstOrder := Order;\n"
           "    end if;\n"
           "  end NoteOrder;\n"
           "  public method Msg(): string\n"
           "    NoteOrder(1);\n"
           "    return \"m\";\n"
           "  end Msg;\n"
           "  public method FreshCause(): owned Exception\n"
           "    NoteOrder(2);\n"
           "    return new Exception(\"c\");\n"
           "  end FreshCause;\n"
           "  public method Boom(): string\n"
           "    NoteOrder(1);\n"
           "    throw new Exception(\"boom\");\n"
           "  end Boom;\n"
           "end Src;\n";
}

// The application: 200 constructions of the exception subclass, each through
// the chain call spelled by `chainArgs`.
std::string appProgram(const std::string& chainArgs, bool catchIt) {
    return "public class MyEx: Exception\n"
           "  public constructor(s: Src) base(" + chainArgs +
           "); end constructor;\n"
           "end MyEx;\n"
           "public class C\n"
           "  public static method Main(): int\n"
           "    var src := new Src();\n"
           "    var caught := 0;\n"
           "    for var i in 0..<200 do\n" +
           (catchIt ? "      try\n"
                      "        using var ex := new MyEx(src);\n"
                      "      catch\n"
                      "        Exception => do caught := caught + 1; end,\n"
                      "      end try;\n"
                    : "      using var ex := new MyEx(src);\n") +
           "    end for;\n"
           "    Console.WriteLine(src.FirstOrder.ToString() + \"|\" + caught.ToString());\n"
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

std::string program(const std::string& chainArgs, bool catchIt) {
    return "module M;\n" + srcClass() + appProgram(chainArgs, catchIt);
}

}  // namespace

// ── the POSITIONAL chain ───────────────────────────────────────────────────
BEZEL_TEST(ownership_builtin_exception_base_chain_arg_ownership_7233,
           chain_positional_fresh_owned_cause_is_released_spec_37_6_31_4) {
    // FAIL-WITHOUT: on the base this leaked "14400 byte(s) in 200 object(s)" —
    // the fresh cause, owned by nobody after the §31.4 snapshot.
    JitResult r = runAotChecked(program("s.Msg(), s.FreshCause()", false));
    // The message argument ran first — the written order of a positional
    // chain — and no exception was thrown.
    expectClean(r, 0, "1|0\n");
}

// ── the NAMED chain, in declaration order ──────────────────────────────────
BEZEL_TEST(ownership_builtin_exception_base_chain_arg_ownership_7233,
           chain_named_in_order_fresh_owned_cause_is_released_spec_37_6_31_4) {
    // FAIL-WITHOUT: on the base this leaked "14400 byte(s) in 200 object(s)".
    JitResult r = runAotChecked(
        program("message := s.Msg(), cause := s.FreshCause()", false));
    expectClean(r, 0, "1|0\n");
}

// ── the REORDERED named chain ──────────────────────────────────────────────
BEZEL_TEST(ownership_builtin_exception_base_chain_arg_ownership_7233,
           chain_reordered_fresh_owned_cause_is_released_spec_22_5_37_6) {
    // FAIL-WITHOUT: on the base the chain site ran its arguments in PARAMETER
    // order (the trace was `1`, not `2`) and leaked "14400 byte(s) in 200
    // object(s)".
    JitResult r = runAotChecked(
        program("cause := s.FreshCause(), message := s.Msg()", false));
    // The cause argument ran FIRST — the order the arguments are WRITTEN in
    // (§22.5).
    expectClean(r, 0, "2|0\n");
}

// ── the `new` site: a REORDERED named construction releases its fresh cause ─
//
// The `new` site of the SAME constructor releases the fresh cause it was
// given — but it read the argument in POSITION 1, not the argument §22.5
// BOUND to the second parameter, so a reordered named construction left the
// fresh cause undisposed.
//
// MEASURED on the base of this fix (r49-m72-7233-r2 @ ac9ad0e16, `build/bezelc
// --sanitize=address`, AOT, 200 iterations): "SUMMARY: AddressSanitizer:
// 14400 byte(s) leaked in 200 allocation(s)" — the fresh cause, 72 bytes per
// construction. GREEN with the fix.
BEZEL_TEST(ownership_builtin_exception_base_chain_arg_ownership_7233,
           new_reordered_fresh_owned_cause_is_released_spec_22_5_37_6) {
    JitResult r = runAotChecked(
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var ex := new Exception(cause := new Exception(\"c\"), message := \"m\");\n"
        "    end for;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectClean(r, 0, "done\n");
}

// ── the REORDERED named chain whose LATER argument THROWS ──────────────────
BEZEL_TEST(ownership_builtin_exception_base_chain_arg_ownership_7233,
           chain_reordered_throwing_argument_releases_the_earlier_cause_spec_36_1_37_6) {
    // FAIL-WITHOUT: on the base the chain site ran the arguments in PARAMETER
    // order, so the throwing argument ran FIRST and the cause never ran at
    // all (the trace was `1`, not `2`); with the §22.5 order the cause runs
    // first and the throwing argument releases it on the unwind edge.
    JitResult r = runAotChecked(
        program("cause := s.FreshCause(), message := s.Boom()", true));
    // The cause ran first, and every construction threw.
    expectClean(r, 0, "2|200\n");
}
