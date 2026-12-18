// fix #10752 — the closure environment destructor freed the §8.6 box a
// still-LIVE captured local holds: every later read of that local was a
// use-after-free.
//
// THE DEFECT.
//
// `var o: Object? := 1;` is a +1 box producer (§8.6). A lambda that captures
// `o` is an escape for the scope-end box release, so the producer's single
// reference is handed to the capture CELL (§27.5) and the capturing env's
// destructor gives it back (`releaseBoxInEnvdtor`, §28.9 / #672). That
// destructor fires when the ENV dies — and an env may die while the captured
// local is still live:
//
//     var o: Object? := 1;
//     var f := lambda() => do o := 4; end;
//     f();
//     f := lambda() => do end;      // <- the capturer is overwritten: the
//                                   //    first env dies HERE
//     r := (case o of var i: int => i, _ => 0);   // <- reads the freed box
//
// MEASURED on the base (r30-c1 @ 71d145919), the issue's own repro, 200
// iterations:
//   * valgrind: "Invalid read of size 8 ... Address ... is 0 bytes inside a
//     block of size 24 free'd ... by bz_box_release ... by bz$lam$0$envdtor";
//   * the program prints 0 instead of 800 — the type test reads the freed
//     box's vtable, does not recognise the int, and the case takes its `_`
//     arm. (The invalid read is INSIDE the runtime's `bz_obj_is_string`, which
//     the generated-code sanitizer does not instrument, so AddressSanitizer
//     reports the leak but not the use-after-free; the VALUE is the oracle.)
//
// THE FIX.
//
// The `string` and function-typed captures already had the repair: suppress
// the early env-destructor release and register ONE release in the OWNER's
// scope — the scope where the local actually dies (#3752's deferral, widened
// by #9736 to a capturer a write can release before the frame ends). A §8.6
// BOX capture now joins them: `lowerLambda` defers the cell's box release to
// the owner's scope whenever the env can die before that scope ends (the
// capturer overwritten, or the capture in a strictly deeper scope), and the
// deferred release performs the env destructor's own box release
// (`emitObjectSlotBoxOp`, which tells a box from a class instance / string /
// function value at RUN TIME and releases ONLY a box).
//
// The accounting is exact: a box capture TRANSFERS the producer's single +1
// into the cell (the local's own scope-end release is suppressed by
// BoxEscapeWalker), so the owner's scope gives that one reference back —
// once, at the scope end, after every env that could read the value is dead
// (`cellFreeEligible_` proves every env non-escaping).
//
// ORACLE. `runAotCheckedLenient` (generated-code AddressSanitizer,
// LeakSanitizer off), 200 iterations; each row asserts the exit code, the
// exact stdout and the absence of an AddressSanitizer error. LSan is off
// because the rows still LEAK the box the capture DISPLACED — the #10160
// mechanism (the store that replaces the cell's content must release the box
// it displaces), which the `case` scrutinee read keeps out of reach; that
// leak is a separate mechanism, filed and declared in
// scripts/gate/sanitizer_leak_exempt.txt, and it is unchanged by this fix
// (4800 B / 200 allocations before and after). Every row is RED on the base.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// Compiled, the sanitizer leg ran, exited normally with the exact output, and
// AddressSanitizer did not fire.
void expectValue(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r) + r.stdoutText;
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

const char* kHeader =
    "module P10752;\nimport System;\n"
    "public class Program\n";

const char* kMain =
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      n := n + Work(k);\n"
    "    end for;\n"
    "    Console.WriteLine(n);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

JitResult runWork(const std::string& work) {
    return runAotCheckedLenient(std::string(kHeader) + work + kMain);
}

}  // namespace

// 1. The issue's literal repro: the capturer is OVERWRITTEN, so the first
// env dies while the captured local is still live. The env destructor must not
// free the box the local holds, and the local must read 4 (§27.5, §8.6,
// §28.9).
BEZEL_TEST(captured_box_envdtor_early_free_10752,
           overwritten_capturer_env_dies_before_local_scope_end_box_survives_spec_27_5_8_6_28_9) {
    expectValue(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 1;\n"
        "    var f := lambda() => do o := 4; end;\n"
        "    f();\n"
        "    f := lambda() => do end;\n"
        "    var r := 0;\n"
        "    r := (case o of var i: int => i, _ => 0);\n"
        "    return r;\n"
        "  end Work;\n"), "800\n");
}

// 2. The other venue the env destructor could fire too early: the capture sits
// in a STRICTLY DEEPER scope, so the env dies at the inner scope's end while
// the local is still live (#3752's `declaredShallower` gate, which the
// `string` capture already serves).
BEZEL_TEST(captured_box_envdtor_early_free_10752,
           capture_in_deeper_scope_env_dies_first_box_survives_spec_27_5_8_6) {
    expectValue(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 1;\n"
        "    do\n"
        "      var f := lambda() => do o := 4; end;\n"
        "      f();\n"
        "    end do;\n"
        "    var r := 0;\n"
        "    r := (case o of var i: int => i, _ => 0);\n"
        "    return r;\n"
        "  end Work;\n"), "800\n");
}
