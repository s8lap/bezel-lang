// fix #11468 (§22.10 / §37.8 / §8.6, v0.377): a primary-constructor
// parameter of type `Object` (or an interface type) is a storage member whose
// OCCUPANT is supplied by the CALLER — the constructor argument §22.8 step 0
// stores into it. That store is IMPLICIT: it is not an AssignmentStmt, and a
// positional parameter carries no FieldDecl initializer, so the box-storage
// pre-pass (`Emitter::collectBoxStorageFields`, LlvmBackend_EscapeAnalysis.cpp)
// could not see it and its join over the module's visible writes was VACUOUS
// for such a field. The field came out of the pre-pass "box only", and the
// generated `Dispose()` released the slot with `bz_box_release` — although the
// slot holds whatever the caller passed.
//
// MEASURED on the base (staging dfeb43c72, v0.377):
//   * a `string` literal in the slot → the release writes the box refcount
//     into the string's own LENGTH word (the literal lives in RELRO) →
//     `AddressSanitizer: SEGV on unknown address 0x3bc308` in `bz_box_release`;
//   * a CLASS INSTANCE in the slot → `bezel: fatal: refcount over-release
//     (box)` (rc=134) — the instance's own holder then disposes it again;
//   * a run-time (heap) `string` in the slot → the same write lands in the
//     heap string's length word: the string is corrupted AND leaks.
//
// §37.8 (v0.377) names the discipline for a location declared `Object` or an
// interface type: "a location declared `Object` or an interface type cannot
// tell a box from a class instance statically, so an implementation that counts
// references tests the occupant at run time at each store into and release of
// such a location". The dynamic box discipline (`emitObjectSlotBoxOp`, #8215)
// IS that test, and it leaves every non-box occupant alone.
//
// THE FIX is in the ONE place that decides: the pre-pass no longer classifies
// a primary-constructor parameter as box-only; it gives it the dynamic
// discipline instead. The DECLARED-field twin (`public V: Object;` written by
// a body store) already reached that verdict through the join — an
// `Object`-typed source is not a boxable value type, so the join excludes the
// field and the dynamic arm takes over.
//
// The capture rule (§22.10, v0.377) is NOT the deciding fact: the fault
// reaches a parameter that IS captured (a body-position reference) exactly as
// it reaches one that is not, because the release looks at the SLOT, not at
// the capture. Both are covered below.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT test harness
#include "test_harness.hpp"

namespace {

using bezel::test::JitResult;
using bezel::test::runAotChecked;

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

std::string repeated(const std::string& line, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += line;
    return out;
}

// The §22.10 class whose primary-constructor parameter is never mentioned in
// a body position, so the capture rule does not capture it — the issue's
// repro, with the `Object` parameter's occupant a `string` literal.
const char* kUncaptured =
    "module M;"
    "import System;"
    "public class K(v: Object)"
    "  public N: int := 1;"
    "end K;"
    "public class Program"
    "  public static method Main(): int"
    "    using var k := new K(\"o\");"
    "    Console.WriteLine(k.N);"
    "    return 0;"
    "  end Main;"
    "end Program;";

// The §22.10 CAPTURED twin: the parameter IS referenced in a body position,
// so the capture rule captures it into a private field — and the release
// still took the slot's occupant for a box.
const char* kCaptured =
    "module M;"
    "import System;"
    "public class K(v: Object)"
    "  public N: int := 1;"
    "  public method Get(): Object => v;"
    "end K;"
    "public class Program"
    "  public static method Main(): int"
    "    using var k := new K(\"o\");"
    "    Console.WriteLine(k.N);"
    "    return 0;"
    "  end Main;"
    "end Program;";

}  // namespace

// #11468, §37.8 / §22.10 (v0.377): the issue's repro — a primary-constructor
// parameter of type `Object` that no body mentions, given a `string` literal.
// RED on the base: `SEGV ... in bz_box_release` (the release wrote the box
// refcount into the string literal's own length word, in RELRO).
BEZEL_TEST(primary_ctor_object_param_release_11468,
           uncaptured_object_param_string_literal_spec_37_8) {
    expectClean(kUncaptured, "1\n");
}

// #11468, §37.8 / §22.10 (v0.377): the CAPTURED twin — the same fault, so the
// same fix (the release looks at the slot, not at the capture).
BEZEL_TEST(primary_ctor_object_param_release_11468,
           captured_object_param_string_literal_spec_37_8) {
    expectClean(kCaptured, "1\n");
}

// #11468, §37.8 / §22.10 (v0.377): a CLASS INSTANCE in the slot. RED on the
// base: `bezel: fatal: refcount over-release (box)` — the instance was
// released as a box and then disposed by its own holder.
BEZEL_TEST(primary_ctor_object_param_release_11468,
           uncaptured_object_param_class_instance_spec_37_8) {
    expectClean(
        "module M;"
        "import System;"
        "public class Dog"
        "  public Name: string := \"rex\";"
        "end Dog;"
        "public class K(v: Object)"
        "  public N: int := 1;"
        "end K;"
        "public class Program"
        "  public static method Main(): int"
        "    using var d := new Dog();"
        "    using var k := new K(d);"
        "    Console.WriteLine(k.N);"
        "    return 0;"
        "  end Main;"
        "end Program;",
        "1\n");
}

// NOT A ROW: the RUN-TIME (heap) `string` occupant. On the base the release
// wrote the box refcount into the heap string's own LENGTH word (the string
// header is `{ data; len; width; rc }`, so `box + 8` is the length), which
// corrupts the string SILENTLY — no crash, so a row asserting "no crash"
// would be green on the base and pin nothing.
//
// The row it could be — one that reads the string's length after the holder's
// disposal and expects it intact — cannot be written as a gtest row: that
// occupant LEAKS today (2 allocations / 35 bytes), a SEPARATE pre-existing
// defect this fix does not address and does not change (MEASURED over 200
// iterations: the base leaks 6965 B / 398 allocations and the tip leaks
// 6965 B / 398 allocations, byte for byte). Its cause is the
// constructor-argument path, not the release discipline: the argument ESCAPES
// (the caller's local does not release it) while §37.8 classifies an `Object`
// location holding a runtime-managed value as a BORROW (the slot takes no
// reference of its own), so nobody drops that one reference. A leaking row
// would also be a NEW row for the leak census (`scripts/leak_census.baseline`)
// whose report is not even deterministic (a pointer that survives in a dead
// stack frame is not reported), so the row would be red and green at random.
//
// The occupant is therefore covered by the lane's probe matrix (row
// `mem_uncaptured_object_heapstr`, 200 iterations, ASan) and reported as
// issue material; see the handback.

// #11468, §37.8 / §22.10 (v0.377): the 200-iteration form of the issue's
// repro. RED on the base (the crash, at the first iteration); GREEN here with
// no LeakSanitizer report.
BEZEL_TEST(primary_ctor_object_param_release_11468,
           uncaptured_object_param_string_literal_loop_200_spec_37_8) {
    expectClean(
        "module M;"
        "import System;"
        "public class K(v: Object)"
        "  public N: int := 1;"
        "end K;"
        "public class Program"
        "  public static method Main(): int"
        "    var i: int := 0;"
        "    while i < 200 do"
        "      using var k := new K(\"o\");"
        "      Console.WriteLine(k.N);"
        "      i := i + 1;"
        "    end while;"
        "    return 0;"
        "  end Main;"
        "end Program;",
        repeated("1\n", 200));
}

// CONTROL 1 of this suite's two (green on the base and on the tip). RED under
// a wrong fix that DROPS the release of a BOX occupant — the "never release a
// primary-constructor parameter" shape, which the commit body names: the
// dynamic release must still release a §8.6 box exactly once, and 200 boxes
// in must be 200 boxes out. A corpus case cannot express the leak count over
// a loop, so this row stays here.
BEZEL_TEST(primary_ctor_object_param_release_11468,
           uncaptured_object_param_box_loop_200_control_spec_8_6) {
    expectClean(
        "module M;"
        "import System;"
        "public class K(v: Object)"
        "  public N: int := 1;"
        "end K;"
        "public class Program"
        "  public static method Main(): int"
        "    var i: int := 0;"
        "    while i < 200 do"
        "      var o: Object := i;"
        "      using var k := new K(o);"
        "      Console.WriteLine(k.N);"
        "      i := i + 1;"
        "    end while;"
        "    return 0;"
        "  end Main;"
        "end Program;",
        repeated("1\n", 200));
}

// CONTROL 2 of this suite's two (green on the base and on the tip). RED under
// a wrong fix that removes the DYNAMIC discipline from the declared-field
// path — the "the run-time occupant test is the problem, drop it" shape,
// which the commit body names: the declared-field twin of the issue's repro
// was already on the dynamic discipline and must stay clean.
BEZEL_TEST(primary_ctor_object_param_release_11468,
           declared_object_field_string_literal_control_spec_37_8) {
    expectClean(
        "module M;"
        "import System;"
        "public class K"
        "  public V: Object := null;"
        "  public N: int := 1;"
        "  public constructor(v: Object)"
        "    V := v;"
        "  end constructor;"
        "end K;"
        "public class Program"
        "  public static method Main(): int"
        "    using var k := new K(\"o\");"
        "    Console.WriteLine(k.N);"
        "    return 0;"
        "  end Main;"
        "end Program;",
        "1\n");
}
