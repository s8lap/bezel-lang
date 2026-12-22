// fix #10751 — a closure that writes a NON-BOX into a box-holding captured
// `Object?` local left the enclosing scope's static box-state bit set, so the
// scope's NEXT store released the closure's value as a box.
//
// THE DEFECT.
//
// `var o: Object? := 1;` is a +1 box producer (§8.6), so the enclosing scope
// keeps a static "this slot holds a box" bit for it (the #2960 state bit). A
// lambda that CAPTURES `o` writes through the shared CELL (§27.5: "Modifications
// to a captured variable inside the lambda are visible outside, and vice
// versa"), and the closure's write REPLACES the cell's content. The enclosing
// frame cannot see that write, so the bit cannot be updated — it goes STALE.
//
//     var o: Object? := 1;              // box A (+1); the bit says "box"
//     var f := lambda() => do o := "t"; end;
//     f();                               // the cell holds the STRING now;
//                                        // the enclosing bit still says "box"
//     o := 2;                            // the store reads the stale bit and
//                                        // hands the STRING to bz_box_release
//
// bz_box_release writes to the block it is given, and a string literal is a
// global constant, so the release WRITES into it.
//
// MEASURED on the base (r30-c1 @ 22cec0f53f, `bezelc --sanitize=address`):
// "AddressSanitizer: SEGV on unknown address ... The signal is caused by a
// WRITE memory access. #0 ... in bz_box_release
// src/runtime/bezel_runtime_refcounting.cpp:1158:25 #1 ... in
// bz$PX.Program$Work$int". With a class instance in the cell instead of a
// string, the same stale bit hands a class instance to bz_box_release —
// "refcount over-release (box)". The issue's own second spelling (the scope's
// next store is `o := new Foo(k)` rather than `o := 2`) crashes the same way.
//
// THE FIX.
//
// The enclosing scope's static box-state bit is DROPPED for a captured local
// whose cell a capturing lambda writes with a DEFINITELY-NON-BOX value
// (`collectBoxCaptureLocals`). The bit lives in the enclosing frame and the
// closure writes the cell through the env, so the frame cannot be told "the
// cell's content is no longer a box"; without the bit the enclosing scope's
// store has no static release to make, and the displaced value's release is
// the RUN-TIME-DISCRIMINATED one (`lowerCapturedBoxLocalReassign` ->
// `emitObjectSlotBoxOp`), which tells a box from a string, a class instance
// and a function value AT RUN TIME — the same discipline the closure's own
// write already uses (§28.9's uniform-across-type-kinds rule).
//
// ORACLE. `runAotChecked` (generated-code AddressSanitizer AND
// LeakSanitizer), 200 iterations per row; each row asserts the exit code, the
// exact stdout and the absence of an AddressSanitizer / LeakSanitizer report.
// A leak makes LeakSanitizer exit 99 and the row FAIL; the crash makes the
// ASan report and the row FAIL. Every row is RED on the base.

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
    "module P10751;\nimport System;\n"
    "public class Foo\n"
    "  public V: int;\n"
    "  public static D: int := 0;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  destructor\n"
    "    Foo.D := Foo.D + 1;\n"
    "  end destructor;\n"
    "end Foo;\n"
    "public class Program\n";

const char* kMain =
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      n := n + Work(k);\n"
    "    end for;\n"
    "    Console.WriteLine(Foo.D);\n"
    "    Console.WriteLine(n);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

JitResult runWork(const std::string& work) {
    return runAotChecked(std::string(kHeader) + work + kMain);
}

}  // namespace

// 1. The issue's literal repro: the closure writes a `string` into the
// box-holding captured local, and the enclosing scope's next store releases
// the value it displaces. The displaced value is the closure's STRING, not a
// box, so the store must not hand it to bz_box_release (§27.5, §8.6, §28.9).
BEZEL_TEST(captured_object_box_closure_nonbox_write_10751,
           closure_writes_string_then_scope_store_does_not_release_it_as_a_box_spec_27_5_8_6_28_9) {
    expectNoLeak(runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 1;\n"
        "    var f := lambda() => do o := \"t\"; end;\n"
        "    f();\n"
        "    o := 2;\n"
        "    return 1;\n"
        "  end Work;\n"), "0\n200\n");
}

// 2. The issue's second spelling: the scope's next store is a CLASS INSTANCE
// rather than a box. Since v0.365 (#10750, §28.3 *Captured owned bindings*)
// that store makes `o` an owned binding, so the closure may not assign it.
BEZEL_TEST(captured_object_box_closure_nonbox_write_10751,
           closure_write_then_scope_stores_a_class_instance_is_rejected_spec_28_3) {
    const JitResult r = runWork(
        "  public static method Work(k: int): int\n"
        "    var o: Object? := 1;\n"
        "    var f := lambda() => do o := \"t\"; end;\n"
        "    f();\n"
        "    o := new Foo(k);\n"
        "    return 1;\n"
        "  end Work;\n");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot assign to captured owned binding `o` inside a closure"));
}
