// fix #10161 — a lambda-CAPTURED `Object?` local that ADOPTS an owned
// instance (`var o: Object? := null; o := new Foo(k);`) LEAKED it on the
// exception path: the adopted instance's destructor never ran.
//
// THE DEFECT.
//
// §28.3 *Adoption* (v0.361): "a location holding no classified value — an
// uninitialized, polymorphic-null, or unclassified (runtime-managed) one —
// adopts the state of the first classified assignment". So after
// `var o: Object? := null; o := new Foo(k);` the local OWNS the instance, and
// §28.3's exception-path discharge must dispose it when the exception leaves
// the scope.
//
// #10087's `collectUnwindIneligible` (src/codegen/LlvmBackend_Setup.cpp)
// excluded EVERY lambda-captured local from the adopted-`Object`-local unwind
// admission (`adoptedObjectUnwindBad_`), so a CAPTURED local got no
// exception-edge discharge at all. MEASURED on r30-c1 (c97ea1e3a) under
// `--sanitize=address`: "3200 byte(s) leaked in 200 allocation(s)", the
// destructor count printed `0` (expected 200).
//
// THE FIX.
//
// The exclusion is removed. Its stated reason — "the slot is reached through
// its capture cell, which the unwind arm does not read" — is not true of the
// unwind arm: `emitDisposals`' unwind arm goes through `boxedStorage`, which
// follows the cell HOLDER to the value, exactly as the normal-exit
// `objectSlotDispose` arm does. And the closure's body cannot defeat the
// discharge:
//   * §28.3 (v0.184) makes a captured owned binding borrow-state throughout
//     the closure — the ownership pass REJECTS a closure that assigns to,
//     transfers or disposes it ("cannot assign to captured owned binding `o`
//     inside a closure … The enclosing scope keeps the disposal obligation"),
//     so a compiling program has a closure that cannot take the value out of
//     the cell;
//   * a closure-body STORE into the local is seen by the walker's store
//     observer, whose source test admits only `null`, a §8.6 box or a
//     `string` — so the cell can never come to hold a LOAN the discharge
//     would wrongly free;
//   * a closure body that CONSUMES or DISPOSES the binding taints it in
//     `unwindIneligible_`, which the unwind registration consults.
//
// The discharge runs through the run-time DISCRIMINATOR
// (`emitObjectSlotDisposal`): a class instance is disposed and reclaimed, a
// §8.6 box or a `string` is left to its own rule (§28.9). #10120's
// discriminated envdtor release leaves a class instance alone, so the
// envdtor and this discharge do not overlap — the instance is disposed
// exactly once.
//
// ORACLE. `runAotChecked` (AddressSanitizer over the generated module and
// LeakSanitizer at exit), 200 iterations. Every row asserts the exit code,
// the exact stdout (the destructor count and the accumulated count) and that
// neither an AddressSanitizer report nor a leak was seen. Every row is RED
// on r30-c1 (destructor count 0, 3200 B leaked) and GREEN with the fix.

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

// LeakSanitizer counted nothing (LSan prints a SUMMARY line only on a leak).
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Compiled, the sanitizer leg ran, exited normally with the exact output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

const char* kHeader =
    "module P10161;\nimport System;\n"
    "public record Sq\n"
    "  public S: int;\n"
    "end Sq;\n"
    "public enum Color Red, Green; end Color;\n"
    "public class Foo\n"
    "  public V: int;\n"
    "  public static D: int := 0;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  destructor\n"
    "    Foo.D := Foo.D + 1;\n"
    "  end destructor;\n"
    "end Foo;\n"
    "public class Program\n"
    "  public static method Boom(k: int): int\n"
    "    if k > 1000 then throw new InvalidOperationException(\"x\"); end if;\n"
    "    return k;\n"
    "  end Boom;\n"
    "  public static method Work(k: int): int\n"
    "    var o: Object? := ";

// The tail of the issue's literal repro: the local adopts `new Foo(k)`, a
// lambda CAPTURES it (§27.5), and the throw leaves the scope with the
// instance still in the cell. §28.3's exception-path discharge disposes it
// there — 200 destructor calls for 200 iterations.
JitResult runCapturedAdoptedUnwind(const std::string& init) {
    return runAotChecked(std::string(kHeader) + init + ";\n"
        "    o := new Foo(k);\n"
        "    var f := lambda() => o is Foo;\n"
        "    var r := Boom(k + 2000);\n"
        "    if f() then r := r + 1; end if;\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      try\n"
        "        n := n + Work(k);\n"
        "      catch ex: InvalidOperationException =>\n"
        "        n := n + 1;\n"
        "      end;\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n");
}

}  // namespace

// 1. the `null` initializer — the issue's literal repro.
BEZEL_TEST(object_local_captured_adopted_unwind_dispose_10161,
           null_initialized_captured_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runCapturedAdoptedUnwind("null"), "200\n200\n");
}

// 2. a §8.6 box (`3`) initializer.
BEZEL_TEST(object_local_captured_adopted_unwind_dispose_10161,
           box_initialized_captured_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runCapturedAdoptedUnwind("3"), "200\n200\n");
}

// 3. an enum value (`Color.Red`, a §8.6 box) initializer.
BEZEL_TEST(object_local_captured_adopted_unwind_dispose_10161,
           enum_initialized_captured_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runCapturedAdoptedUnwind("Color.Red"), "200\n200\n");
}

// 4. a record (`new Sq(k)`, a §8.6 box) initializer.
BEZEL_TEST(object_local_captured_adopted_unwind_dispose_10161,
           record_initialized_captured_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runCapturedAdoptedUnwind("new Sq(k)"), "200\n200\n");
}

// 5. a `string` initializer.
BEZEL_TEST(object_local_captured_adopted_unwind_dispose_10161,
           string_initialized_captured_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runCapturedAdoptedUnwind("\"s\""), "200\n200\n");
}
