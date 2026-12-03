// fix #10120 — a lambda-CAPTURED `Object?` local whose initializer minted a
// §8.6 box, and which a later store rebinds, had its cell's FINAL content
// handed to bz_box_release by the capturing lambda's environment destructor.
//
// THE DEFECT.
//
// `var o: Object? := 3;` is a +1 box producer. A lambda that captures `o` is
// an escape for the scope-end box release, so the box's single reference is
// given back by the capturing env's destructor instead (§27.5 / §28.9, #672:
// `releaseBoxInEnvdtor`). That destructor loaded the cell and called
// bz_box_release on whatever it held, on the assumption that the cell still
// held the producer's box. A store breaks the assumption:
//
//     var o: Object? := 3;
//     o := new Foo(k);                 // the cell now holds a Foo
//     var f := lambda() => o is Foo;
//     var r := Boom(k + 2000);         // throws: `o := null;` never runs
//
// On the exception path the env died with the Foo still in the cell, and the
// release of a class instance as a box aborted with "bezel: fatal: refcount
// over-release (box)" (exit 134). A `string` stored the same way crashed in
// bz_box_release (SEGV). MEASURED on r30-c1 e97e3952c, 200 iterations.
// (The issue's hypothesis that the store released the box is refuted by the
// IR: the store is a plain `store`, the box `3` is never released — that leak
// is #10160.)
//
// THE FIX. collectBoxCaptureLocals keeps a WRITTEN box-producer local in
// boxCaptureLocals_ only when every write is a plain `:=` whose source is a
// fresh box or definitely not a box, no write is an `out`/`ref` argument, and
// one env holds the cell; lowerLambda then releases (and, for a second
// capture, retains) the cell content only when its run-time value IS a box
// (emitObjectSlotBoxOp). Every other written local keeps its content
// unreleased: a leak, never a second release.
//
// ORACLE. `runAotCheckedLenient` (generated-code AddressSanitizer, LeakSanitizer
// off), 200 iterations; each row asserts the exit code, the exact stdout and
// the absence of an AddressSanitizer error and of the runtime's §28.9
// over-release check. The over-release abort and the bz_box_release SEGV are
// crashes, so they fail the leg. LSan is off because the rows still LEAK the
// displaced box (#10160) and, in the Foo rows, the adopted Foo on the exception
// path (#10161), which are separate mechanisms, filed and declared in
// scripts/gate/sanitizer_leak_exempt.txt. Every row is RED on r30-c1.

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
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
void expectNoOverRelease(const JitResult& r, const std::string& out) {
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
    "module P10120;\nimport System;\n"
    "public class Foo\n"
    "  public V: int;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "end Foo;\n"
    "public class Program\n"
    "  public static method Boom(k: int): int\n"
    "    if k > 1000 then throw new InvalidOperationException(\"x\"); end if;\n"
    "    return k;\n"
    "  end Boom;\n";

const char* kMain =
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      try\n"
    "        n := n + Work(k);\n"
    "      catch ex: InvalidOperationException =>\n"
    "        n := n + 1;\n"
    "      end;\n"
    "    end for;\n"
    "    Console.WriteLine(n);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

JitResult runWork(const std::string& work) {
    return runAotCheckedLenient(std::string(kHeader) + work + kMain);
}

}  // namespace

// 1. The issue's literal repro: the box `3` displaced by a class instance,
// then captured, then an exception leaves the scope (§27.5, §8.6, §28.9).
BEZEL_TEST(captured_object_box_written_envdtor_10120, issue_repro_box_displaced_by_class_then_captured_unwind_no_over_release_spec_28_9) {
    expectNoOverRelease(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    o := new Foo(k);\n"
        "    var f := lambda() => o is Foo;\n"
        "    var r := Boom(k + 2000);\n"
        "    if f() then r := r + 1; end if;\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"), "200\n");
}

// 2. The capture comes FIRST and the store goes through the cell (§27.5:
// "Modifications to a captured variable ... are visible outside, and vice
// versa"); the env still finds the Foo there on the exception path.
BEZEL_TEST(captured_object_box_written_envdtor_10120, captured_then_box_displaced_by_class_unwind_no_over_release_spec_27_5) {
    expectNoOverRelease(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    var f := lambda() => o is Foo;\n"
        "    o := new Foo(k);\n"
        "    var r := Boom(k + 2000);\n"
        "    if f() then r := r + 1; end if;\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"), "200\n");
}

// 3. The box displaced by a `string` (§28.9: runtime-managed, not a box): the
// env must not hand the string to bz_box_release (r30-c1: SEGV inside it).
BEZEL_TEST(captured_object_box_written_envdtor_10120, box_displaced_by_string_then_captured_unwind_no_box_release_of_string_spec_8_6) {
    expectNoOverRelease(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    o := \"s\";\n"
        "    var f := lambda() => o is Foo;\n"
        "    var r := Boom(k + 2000);\n"
        "    if f() then r := r + 1; end if;\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"), "200\n");
}

// 4. TWO lambdas capture the written local: each env would release the
// cell's final content (the second capture's retain landed on what the cell
// held then), so the written local is left out of the envdtor release.
BEZEL_TEST(captured_object_box_written_envdtor_10120, box_displaced_by_class_captured_by_two_lambdas_unwind_no_over_release_spec_27_5) {
    expectNoOverRelease(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    o := new Foo(k);\n"
        "    var f := lambda() => o is Foo;\n"
        "    var g := lambda() => o is int;\n"
        "    var r := Boom(k + 2000);\n"
        "    if f() and g() then r := r + 1; end if;\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"), "200\n");
}

// 5. TWO lambdas capture the box, THEN a box is stored through the shared
// cell, on the normal path: the second capture retained the box `3`, and both
// envs released the cell's final box `4`, whose single reference was the
// store's (r30-c1: refcount over-release (box)). The written local is left out
// of the envdtor release.
BEZEL_TEST(captured_object_box_written_envdtor_10120, box_captured_by_two_lambdas_then_box_stored_no_over_release_spec_27_5) {
    expectNoOverRelease(runAotCheckedLenient(std::string(kHeader) +
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 3;\n"
        "    var f := lambda() => o is int;\n"
        "    var g := lambda() => o is int;\n"
        "    o := 4;\n"
        "    var r := k;\n"
        "    if f() and g() then r := r + 1; end if;\n"
        "    return r;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      n := n + Work(k);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"), "20100\n");
}
