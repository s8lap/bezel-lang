// fix #10087 — an `Object?` local whose INITIALIZER is not a class instance
// (a §8.6 box, an enum, a record, a `string`, `null`) ADOPTS the owned state of
// a later `o := new Foo(k);`, and the backend never disposed the adopted
// instance: not at the §28.7 drop-on-overwrite, not on the unwind.
//
// THE DEFECT.
//
// §28.3 *Adoption* (v0.361): a location holding no classified value — "an
// uninitialized, polymorphic-null, or unclassified (runtime-managed) one" —
// adopts the state of the first classified assignment, so after
// `var o: Object? := 3; o := new Foo(k);` the local OWNS the instance. §28.7
// then disposes the displaced owned value at the next store (`o := null;`,
// `o := 5;`), and an exception leaving the scope discharges it (§28.3, the
// exception-path discharge). The ownership pass agrees (it accepts these
// programs and tracks `o` as owned), but codegen classified the local by its
// INITIALIZER FORM (`unwindOwnedLocalClass`): a box / enum / record / string /
// `null` initializer is not a class instance, so neither
// `disposeDisplacedOwnedClassLocal` nor `registerUnwindOwnedLocal` admitted
// it, and every adopted `Foo` leaked (MEASURED on r30-c1 0961c43a5 under
// `--sanitize=address`: 3200 bytes in 200 allocations per program, the
// destructor never ran).
//
// THE FIX. Codegen follows the ownership pass's adoption decision: the pass
// records its converged state at each store (`AssignmentStmt::lhsOwnedAtStore`
// / `rhsOwnedAtStore`, final emit pass only), the §28.7 pass admits an
// `Object`/interface local whose displaced value is OWNED at that store, and
// the unwind registration admits one that adopts an owned instance and never
// holds anything but that instance, `null`, a box or a string. Both dispose
// through the run-time discriminator (`emitObjectSlotDisposal`), which leaves
// a box / string value to its own rule.
//
// ORACLE. `runAotChecked` (AddressSanitizer over the generated module and
// LeakSanitizer at exit), 200 iterations. Every row prints `Foo`'s destructor
// count (200: each adopted instance disposed exactly once) and asserts no
// sanitizer report and no leak. Every row is RED on r30-c1 (destructor count
// 0, 3200 bytes leaked).
//
// The scope-end shape (`o := new Foo(k);` then the end of the scope) is
// rejected by the ownership pass for every non-class initializer, so it is not
// a runtime row here; it is filed separately.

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
    "module P10087;\nimport System;\n"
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

// The §28.7 rows: the local adopts `new Foo(k)`, and the next store (`null`
// or a box) displaces the adopted instance.
JitResult runOverwrite(const std::string& init, const std::string& next) {
    return runAotChecked(std::string(kHeader) +
        "  public static method Main(): int\n"
        "    for var k in 0..<200 do\n"
        "      var o: Object? := " + init + ";\n"
        "      o := new Foo(k);\n"
        "      o := " + next + ";\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    return 0;\n  end Main;\nend Program;\n");
}

// The unwind rows: `Boom` throws while the local holds the adopted instance,
// so the store that would have displaced it never runs. Every call throws, so
// `n` counts 200 catches.
JitResult runUnwind(const std::string& init) {
    return runAotChecked(std::string(kHeader) +
        "  public static method Boom(k: int): int\n"
        "    if k > 1000 then throw new InvalidOperationException(\"x\"); end if;\n"
        "    return k;\n"
        "  end Boom;\n"
        "  public static method Work(k: int): int\n"
        "    var o: Object? := " + init + ";\n"
        "    o := new Foo(k);\n"
        "    var r := Boom(k + 2000);\n"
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
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

// 1. a §8.6 box (`3`) initializer, the adopted instance displaced by `null` (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, box_initialized_object_local_adopted_instance_disposed_on_rebind_to_null) {
    expectClean(runOverwrite("3", "null"), "200\n");
}

// 2. a §8.6 box (`3`) initializer, the adopted instance displaced by a box (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, box_initialized_object_local_adopted_instance_disposed_on_rebind_to_box) {
    expectClean(runOverwrite("3", "5"), "200\n");
}

// 3. a §8.6 box (`3`) initializer, the adopted instance left by an exception
// (§28.3 exception-path discharge).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, box_initialized_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runUnwind("3"), "200\n200\n");
}

// 4. an enum value (`Color.Red`, a §8.6 box) initializer, the adopted instance displaced by `null` (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, enum_initialized_object_local_adopted_instance_disposed_on_rebind_to_null) {
    expectClean(runOverwrite("Color.Red", "null"), "200\n");
}

// 5. an enum value (`Color.Red`, a §8.6 box) initializer, the adopted instance displaced by a box (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, enum_initialized_object_local_adopted_instance_disposed_on_rebind_to_box) {
    expectClean(runOverwrite("Color.Red", "5"), "200\n");
}

// 6. an enum value (`Color.Red`, a §8.6 box) initializer, the adopted instance left by an exception
// (§28.3 exception-path discharge).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, enum_initialized_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runUnwind("Color.Red"), "200\n200\n");
}

// 7. a record (`new Sq(k)`, a §8.6 box) initializer, the adopted instance displaced by `null` (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, record_initialized_object_local_adopted_instance_disposed_on_rebind_to_null) {
    expectClean(runOverwrite("new Sq(k)", "null"), "200\n");
}

// 8. a record (`new Sq(k)`, a §8.6 box) initializer, the adopted instance displaced by a box (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, record_initialized_object_local_adopted_instance_disposed_on_rebind_to_box) {
    expectClean(runOverwrite("new Sq(k)", "5"), "200\n");
}

// 9. a record (`new Sq(k)`, a §8.6 box) initializer, the adopted instance left by an exception
// (§28.3 exception-path discharge).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, record_initialized_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runUnwind("new Sq(k)"), "200\n200\n");
}

// 10. a `string` literal initializer, the adopted instance displaced by `null` (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, string_initialized_object_local_adopted_instance_disposed_on_rebind_to_null) {
    expectClean(runOverwrite("\"s\"", "null"), "200\n");
}

// 11. a `string` literal initializer, the adopted instance displaced by a box (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, string_initialized_object_local_adopted_instance_disposed_on_rebind_to_box) {
    expectClean(runOverwrite("\"s\"", "5"), "200\n");
}

// 12. a `string` literal initializer, the adopted instance left by an exception
// (§28.3 exception-path discharge).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, string_initialized_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runUnwind("\"s\""), "200\n200\n");
}

// 13. `null` (the polymorphic-null state) initializer, the adopted instance displaced by `null` (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, null_initialized_object_local_adopted_instance_disposed_on_rebind_to_null) {
    expectClean(runOverwrite("null", "null"), "200\n");
}

// 14. `null` (the polymorphic-null state) initializer, the adopted instance displaced by a box (§28.7).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, null_initialized_object_local_adopted_instance_disposed_on_rebind_to_box) {
    expectClean(runOverwrite("null", "5"), "200\n");
}

// 15. `null` (the polymorphic-null state) initializer, the adopted instance left by an exception
// (§28.3 exception-path discharge).
BEZEL_TEST(object_slot_adopted_owned_dispose_10087, null_initialized_object_local_adopted_instance_disposed_on_unwind) {
    expectClean(runUnwind("null"), "200\n200\n");
}
