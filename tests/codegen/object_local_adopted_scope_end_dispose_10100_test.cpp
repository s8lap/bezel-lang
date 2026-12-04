// fix #10100 — an `Object?` local whose INITIALIZER is not a class instance
// (a §8.6 box, an enum, a record, a `string`, `null`) that ADOPTS an owned
// instance (`o := new Foo(k);`) was REJECTED at scope end ("owned value in `o`
// would be dropped here without disposal"), even though the ownership pass
// tracks the local as owning the adopted instance and codegen disposes it.
//
// THE DEFECT.
//
// §28.3 *Adoption* (v0.361): "a location holding no classified value — an
// uninitialized, polymorphic-null, or unclassified (runtime-managed) one —
// adopts the state of the first classified assignment". So after
// `var o: Object? := 3; o := new Foo(k);` the local OWNS the instance, and
// §28.3's affine auto-drop (K3.14) disposes it at the scope end — the same
// verdict the class-initialised (`var o: Object? := new Foo(k);`) and the
// `Foo?`-null-initialised (`var o: Foo? := null;`) twins get.
//
// The ownership pass's auto-drop eligibility (`localDropOnOverwriteCovered`,
// src/ownership/Ownership.cpp) classified the local by its INITIALIZER FORM,
// so a non-class initializer left the local outside the drop-on-overwrite
// coverage and it kept the §28.3 hard discharge error. MEASURED on r30-c1
// (c97ea1e3a): the repro is REJECTED at the scope end.
//
// THE FIX.
//
// The ownership pass admits the `Object`/interface-typed local to the
// drop-on-overwrite coverage (the coverage set the affine auto-drop reads):
// codegen DOES implement that drop-on-overwrite — the `adoptedOwned` arm of
// `disposeDisplacedOwnedClassLocal` (#10087) discharges the displaced owned
// instance through the run-time discriminator, and leaves a loan, a box or a
// string alone. Codegen then registers the scope-end discharge for it, again
// through the run-time discriminator (`emitObjectSlotDisposal`): a class
// instance is disposed and reclaimed, a §8.6 box or a `string` is left to its
// own rule (§28.9).
//
// ORACLE. `runAotChecked` (AddressSanitizer over the generated module and
// LeakSanitizer at exit), 200 iterations. Every row asserts the exit code,
// the exact stdout (the destructor count) and that neither an
// AddressSanitizer report nor a leak was seen. Every row is RED on r30-c1
// (the program is REJECTED at compile time) and GREEN with the fix.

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
    "module P10100;\nimport System;\n"
    "public record Sq\n"
    "  public S: int; public constructor(S: int) this.S := S; end constructor;\n"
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
    "public class Program\n";

// The scope-end shape: the local adopts `new Foo(k)` and the scope ends with
// the instance still in the slot. §28.3's affine auto-drop (K3.14) disposes
// it there — 200 destructor calls for 200 iterations.
JitResult runScopeEnd(const std::string& init) {
    return runAotChecked(std::string(kHeader) +
        "  public static method Main(): int\n"
        "    for var k in 0..<200 do\n"
        "      var o: Object? := " + init + ";\n"
        "      o := new Foo(k);\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n");
}

}  // namespace

// 1. a §8.6 box (`3`) initializer.
BEZEL_TEST(object_local_adopted_scope_end_dispose_10100,
           box_initialized_object_local_adopted_instance_disposed_at_scope_end) {
    expectClean(runScopeEnd("3"), "200\n");
}

// 2. an enum value (`Color.Red`, a §8.6 box) initializer.
BEZEL_TEST(object_local_adopted_scope_end_dispose_10100,
           enum_initialized_object_local_adopted_instance_disposed_at_scope_end) {
    expectClean(runScopeEnd("Color.Red"), "200\n");
}

// 3. a record (`new Sq(k)`, a §8.6 box) initializer.
BEZEL_TEST(object_local_adopted_scope_end_dispose_10100,
           record_initialized_object_local_adopted_instance_disposed_at_scope_end) {
    expectClean(runScopeEnd("new Sq(k)"), "200\n");
}

// 4. a `string` initializer.
BEZEL_TEST(object_local_adopted_scope_end_dispose_10100,
           string_initialized_object_local_adopted_instance_disposed_at_scope_end) {
    expectClean(runScopeEnd("\"s\""), "200\n");
}

// 5. `null` (the polymorphic-null state) initializer — the `Object?` twin of
// the accepted `Foo?`-null-initialised shape.
BEZEL_TEST(object_local_adopted_scope_end_dispose_10100,
           null_initialized_object_local_adopted_instance_disposed_at_scope_end) {
    expectClean(runScopeEnd("null"), "200\n");
}
