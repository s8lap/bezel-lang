// fix #10160 — a store into a lambda-CAPTURED box-producer `Object?` local
// never released the §8.6 box the store DISPLACED, so every store leaked
// 24 bytes.
//
// THE DEFECT.
//
// `var o: Object? := 3;` is a +1 box producer (§8.6). A lambda that captures
// `o` is an escape for the scope-end box release, so the producer's single
// reference is given back by the capturing env's destructor instead (§27.5 /
// §28.9, #672 / #802). That destructor releases the CELL's FINAL content, so
// the value the variable holds BETWEEN two stores is owned by NOBODY: the
// store that replaces it dropped the reference on the floor.
//
//     var o: Object? := 3;      // box A (+1)
//     o := 4;                   // displaces A — A leaks
//     var f := lambda() => o is int;
//
// MEASURED on the base (r44-c61-10120, c6cf16368): "SUMMARY: AddressSanitizer:
// 4800 byte(s) leaked in 200 allocation(s)" over 200 iterations — 24 B per
// store, exactly the issue's figure. The program's stdout was correct
// throughout, so the leak was the only defect.
//
// THE FIX.
//
// collectBoxCaptureLocals records the captured box-producer locals whose
// `:=` store must release the box the store displaces: the local is a +1 box
// producer, captured by ONE env (or by several whose captures all FOLLOW the
// stores), every write is a plain `:=` whose source is a FRESH box or
// DEFINITELY not a box, the local is never an `out`/`ref` recipient, and the
// capture-ignoring escape walk finds no other use of the local that forwards
// the box. The store then gives the displaced value's reference back, through
// the cell: the store DISCHARGES the env's claim on the value it replaces and
// the env's destructor claims the one the store left behind, so each box is
// released exactly once.
//
// The release is emitted through the run-time discriminator
// `emitObjectSlotBoxOp`, so a class instance, a `string` or a function value
// in the cell is left to its own rule (§28.9) and only a §8.6 box is
// released.
//
// ORACLE. `runAotChecked` (generated-code AddressSanitizer AND
// LeakSanitizer), 200 iterations per row; each row asserts the exit code, the
// exact stdout and the absence of an AddressSanitizer error. A leak makes
// LeakSanitizer exit 99 and the row FAIL. Every row is RED on the base.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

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

// Compiled, the sanitizer leg ran, exited normally with the exact output, and
// neither AddressSanitizer nor LeakSanitizer fired.
void expectNoLeak(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r) + r.stdoutText;
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

const char* kHeader =
    "module P10160;\nimport System;\n"
    "public class Foo\n"
    "  public V: int;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "end Foo;\n"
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
    return runAotChecked(std::string(kHeader) + work + kMain);
}

}  // namespace

// 1. The issue's literal repro: the store that displaces the producer's box
// comes BEFORE the capture, so the box is released through the local's own
// slot (§8.6, §28.9, §27.5).
BEZEL_TEST(captured_object_box_reassign_10160,
           store_before_capture_releases_displaced_box_spec_8_6_28_9) {
    expectNoLeak(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    o := 4;\n"
        "    var f := lambda() => o is int;\n"
        "    var r := k;\n"
        "    if f() then r := r + 1; end if;\n"
        "    return r;\n"
        "  end Work;\n"), "20100\n");
}

// 2. A `string` and then a class instance displace the producer's box: the
// store must release the BOX and leave the class instance to §28.3's
// adoption rules (§8.6, §28.3, §28.9).
BEZEL_TEST(captured_object_box_reassign_10160,
           string_then_class_displaces_box_releases_box_only_spec_8_6_28_3) {
    expectNoLeak(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    o := \"s\";\n"
        "    o := new Foo(k);\n"
        "    var f := lambda() => o is Foo;\n"
        "    var r := k;\n"
        "    if f() then r := r + 1; end if;\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"), "20100\n");
}

// 3. The capture comes FIRST and the store goes through the shared cell
// (§27.5: "Modifications to a captured variable inside the lambda are
// visible outside, and vice versa"); the box the store displaces is the one
// the env claimed, so the store discharges that claim.
BEZEL_TEST(captured_object_box_reassign_10160,
           store_after_capture_releases_displaced_box_spec_27_5_8_6) {
    expectNoLeak(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    var f := lambda() => o is int;\n"
        "    o := 4;\n"
        "    var r := k;\n"
        "    if f() then r := r + 1; end if;\n"
        "    return r;\n"
        "  end Work;\n"), "20100\n");
}

// 4. The store happens INSIDE the capturing lambda's body: the body is a
// separate function, so the release is keyed by the captured SYMBOL and the
// box it displaces is released through the cell the body writes.
BEZEL_TEST(captured_object_box_reassign_10160,
           store_inside_lambda_body_releases_displaced_box_spec_27_5_8_6) {
    expectNoLeak(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    var f := lambda(): bool => do o := 4; return o is int; end;\n"
        "    var r := k;\n"
        "    if f() then r := r + 1; end if;\n"
        "    return r;\n"
        "  end Work;\n"), "20100\n");
}

// 5. TWO lambdas capture the same local: the store precedes both captures,
// so every env claimed the SAME value and the two destructors release it
// twice against the producer's +1 and the second capture's retain (§27.5,
// §8.6, §28.9).
BEZEL_TEST(captured_object_box_reassign_10160,
           two_lambdas_store_before_captures_releases_displaced_box_spec_27_5_8_6) {
    expectNoLeak(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    o := 4;\n"
        "    var f := lambda() => o is int;\n"
        "    var g := lambda() => o is int;\n"
        "    var r := k;\n"
        "    if f() and g() then r := r + 1; end if;\n"
        "    return r;\n"
        "  end Work;\n"), "20100\n");
}
