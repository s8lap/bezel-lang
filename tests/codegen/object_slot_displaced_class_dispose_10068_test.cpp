// fix #10068 (and the #10035 fix-forward) — an `Object?` local whose
// INITIALIZER was a class instance ran the owned-CLASS dispose protocol on
// whatever value the slot held later, so a §8.6 box or a `string` stored over
// the instance was disposed as a class.
//
// THE DEFECT.
//
// §28.7 (v0.361) disposes the displaced value of an OWNED location at the
// rebind and §28.2 disposes an owned local at its scope end. A local declared
// `Object?` and initialized with `new Foo(k)` is classified owned by that
// initializer (`unwindOwnedLocalClass` / `classOfLocal`), and the backend
// registered it with the plain class protocol: the vtable's slot-2 Dispose,
// then the reclaim (`free`). But §5.1 / §8.6 let a later store put ANY value
// in the slot: `o := 5` leaves a §8.6 box there, `o := "s"` a `string`. Those
// are runtime-managed (§28.9, v0.361) — §28.1: "a runtime-managed value there
// — a boxed value, a `string`, a function value — carries no obligation, the
// discharge points disposing nothing for it (§8.7)" — and §28.3's
// *unclassified* state is exactly "a runtime-managed value stored over a
// classified one, which the store displaced". The class protocol over them:
//
//   * at the rebind, the §8.6 box arm (src/codegen/LlvmBackend_Stmts.cpp)
//     released the displaced box through `bz_box_release`, and THEN the §28.7
//     displaced-class pass (`disposeDisplacedOwnedClassLocal`, which was not
//     gated on the box state bit) disposed + freed the SAME pointer:
//     heap-use-after-free (`o := 5; o := 6;`);
//   * a displaced string LITERAL (a global) was read as a vtable and handed to
//     `free`: global-buffer-overflow (`o := "s"; o := null;`, and `o := "s";`
//     alone at the scope end).
//
// #10035 (6c3c6ca19) made the `null` literal source box-release-eligible, so
// `o := 5; o := null;` — clean before it — took the same double release.
//
// THE FIX. One owner per displaced pointer. A value a box / string release arm
// of the slot owns (its state bit is set) is skipped by the owned-class pass
// WITHOUT being read; every other value goes through the runtime discriminator
// `emitObjectSlotDisposal` (#8118), which disposes + reclaims a class
// instance exactly as before and leaves a box / string / function value to its
// own rule. A slot whose DECLARED type is a class is unchanged.
//
// ORACLE. `runAotChecked` (the AddressSanitizer pass over the generated module
// and LeakSanitizer at exit); every row asserts the program's own output, no
// AddressSanitizer report and no leak, over 200 iterations.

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

JitResult run(const std::string& body, const std::string& members = "") {
    return runAotChecked(std::string(
        "module P10068;\nimport System;\n"
        "public class Foo\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end Foo;\n"
        "public class Program\n") + members +
        "  public static method Main(): int\n" + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

// 1. THE ISSUE'S FIRST REPRO (rev-m45 rc02): the second rebind displaces the
// box the first one stored. The box arm releases it; the class pass must not
// dispose it again. heap-use-after-free on r30-c1.
BEZEL_TEST(object_slot_displaced_class_dispose_10068, class_initialized_object_local_box_rebound_to_box_releases_once) {
    expectClean(run(R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var o2: Object? := new Foo(k);
      o2 := 5;
      o2 := 6;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}

// 2. THE ISSUE'S SECOND REPRO: the displaced value is a `string` literal — a
// global, never a class instance. global-buffer-overflow on r30-c1.
BEZEL_TEST(object_slot_displaced_class_dispose_10068, class_initialized_object_local_string_rebound_to_null_is_not_class_disposed) {
    expectClean(run(R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var o3: Object? := new Foo(k);
      o3 := "s";
      o3 := null;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}

// 3. THE SCOPE END (#10068's second half): the `string` literal stored over
// the class instance is still in the slot when the iteration's scope ends.
// The owned-class scope-end discharge ran the class protocol on it — the
// literal (a global) read as a vtable and handed to `free`:
// global-buffer-overflow on r30-c1 (and after the reassignment-site fix).
BEZEL_TEST(object_slot_displaced_class_dispose_10068, class_initialized_object_local_holding_string_at_scope_end_is_not_class_disposed) {
    expectClean(run(R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var o2: Object? := new Foo(k);
      o2 := "s";
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}

// 4. THE UNWIND: the same slot left by an exception (k > 100 throws). The
// unwind-only discharge of the owned local (`registerUnwindOwnedLocal`) ran
// the class protocol on the `string` literal: global-buffer-overflow on
// r30-c1. 101 normal iterations add 10*k, 99 catches add 1.
BEZEL_TEST(object_slot_displaced_class_dispose_10068, class_initialized_object_local_holding_string_on_unwind_is_not_class_disposed) {
    expectClean(run(R"BZL(
    var n := 0;
    for var k in 0..<200 do
      try
        var o: Object? := new Foo(k);
        o := "s";
        n := n + Boom(k * 10);
      catch
        InvalidOperationException => do n := n + 1; end
      end try;
    end for;
    Console.WriteLine(n);
)BZL", R"BZL(
  public static method Boom(k: int): int
    if k > 1000 then throw new InvalidOperationException("x"); end if;
    return k;
  end Boom;
)BZL"), 0, "50599\n");
}
