// fix #10035 — rebinding an `Object`-typed slot to the `null` LITERAL never
// released the §8.6 box the slot held.
//
// THE DEFECT.
//
// §8.6 (v0.361): "When a value type is used where `Object` (or an interface
// implemented by the value type) is expected, the value is boxed: a
// heap-allocated wrapper holding the value." §28.9 (v0.361): a boxed value is
// RUNTIME-MANAGED — "the type's lifetime is managed by the runtime without
// user involvement" — so the holder of the box's reference gives it back when
// the slot stops naming it, and the runtime reclaims the box exactly once (the
// spec's opening: "The compiler tracks ownership of every heap object and
// ensures that each one is disposed exactly once").
//
// The slot's displaced value is given back at the REBIND: `o := <source>`
// releases the value the slot held before the store. The store site's
// classifier (`Emitter::boxLocalAssignmentSourceKind`, src/codegen/
// LlvmBackend_Setup.cpp) answers one of three things for the SOURCE: "+1" (a
// fresh box the source minted), "0" (DEFINITELY not a box) and "-1" (an
// `Object`/interface value whose provenance the static type cannot say — a
// leak is safer than handing a class instance to `bz_box_release`).
//
// The `null` LITERAL was answered "-1". Its static type is the polymorphic-null
// annotation `Object?` (src/sema/ExprTypecheck_Exprs.cpp), so the
// static-type arms of the classifier cannot tell it from an `Object`-typed
// value of unknown provenance — but a null literal holds NO value at all, so
// it is exactly a "0". The "-1" answer had two consequences, both leaks:
//
//   * the escape walk (`BoxEscapeWalker`) reads an unknown-provenance
//     assignment as an ESCAPE, so `collectBoxReleaseEligible` never admitted
//     the local to `boxReleaseEligible_` / `boxReassignedLocals_`, so
//     `lowerLocalDecl` armed NO box state bit for it — and the reassignment
//     arm (src/codegen/LlvmBackend_Stmts.cpp) has no state bit to release the
//     displaced box through;
//   * the reassignment arm suppresses the displaced-box release outright when
//     the source kind is "-1" ("an unknown source defensively suppresses the
//     old release and clears the bit (safe leak)").
//
// MEASURED on the base (`r30-c1` @ `48282a486`), `bezelc --sanitize=address`,
// the issue's own repro: "SUMMARY: AddressSanitizer: 4800 byte(s) leaked in
// 200 allocation(s)" — one §8.6 box per iteration, never released.
//
// THE FIX.
//
// The `null` LITERAL is classified "DEFINITELY NOT A BOX" (0) wherever the
// source kind is decided: the LOCAL / `for`-variable slot's classifier
// (`boxLocalAssignmentSourceKind`) and the FIELD slot's lvalue gate
// (`isBoxFieldLvalue`, whose null-source store now takes the box discipline
// and releases the displaced box). A null source is the one source whose kind
// is known, and it is precisely the source that DISPLACES a box: the rebind
// releases it, and the slot's state bit records false ("a class/string/null
// source records false after the store"), so the scope end does not release it
// a second time.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a leak
// fails the row and no double free can hide. `runAot` CANNOT be the oracle
// here: it does not run the AddressSanitizer pass over the generated module
// (only `runAotChecked` sets `opts.sanitizeAddress`), so the leak would go
// unreported and every row would be green on the base — pinning nothing.
// The rows LOOP (200 iterations inside the program), so the leak cannot hide
// under the sanitizer's noise.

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

JitResult run(const std::string& members, const std::string& body) {
    return runAotChecked(std::string("module P10035;\nimport System;\n"
        "import System.Collections;\n"
        "public class Program\n") + members +
        "  public static method Main(): int\n" + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

// 1. THE ISSUE'S LITERAL REPRO (module P08). The §8.6 box the `:= k` binding
// minted is displaced by the `o := null` rebind and released there.
BEZEL_TEST(object_slot_null_rebind_leak_10035, object_local_null_assign_rebind_releases_displaced_box) {
    expectClean(run("", R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var o: Object? := k;
      o := null;
      if o is int then n := n + 1; end if;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}

// 2. The `for`-variable shape: an `Object`-annotated loop variable holds a
// FRESH §8.6 box per iteration (§21.4), and the rebind releases that box.
BEZEL_TEST(object_slot_null_rebind_leak_10035, object_for_null_assign_rebind_releases_per_iteration_box) {
    expectClean(run("", R"BZL(
    var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);
    var n := 0;
    for var k in 0..<200 do
      for var c: Object? in a do c := null; if c is int then n := n + 1; end if; end for;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}

// 3. The rebind is followed by ANOTHER rebind. The second `o := null` finds a
// slot that is ALREADY null: the state bit says "not a box", so nothing is
// released and nothing is released twice. The `o := 7` that follows mints a
// second box, which the scope end releases.
BEZEL_TEST(object_slot_null_rebind_leak_10035, object_local_null_assign_then_rebind_releases_both_boxes) {
    expectClean(run("", R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var o: Object? := k;
      o := null;
      o := null;
      o := 7;
      if o is int then n := n + 1; end if;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "200\n");
}

// 4. The FIELD shape: an `Object?` field of a class, rebound to null. The
// field's own box-storage discipline releases the displaced box.
BEZEL_TEST(object_slot_null_rebind_leak_10035, object_field_null_assign_rebind_releases_displaced_box) {
    expectClean(run(R"BZL(
  public class Holder
    public o: Object?;
    public constructor() end constructor;
  end Holder;
)BZL", R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var h := new Holder();
      h.o := 7;
      h.o := null;
      if h.o is int then n := n + 1; end if;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}

// 5. A `string` source: the `char` element is boxed (§4.6 / §8.6) and the
// rebind releases that per-iteration box.
BEZEL_TEST(object_slot_null_rebind_leak_10035, object_for_string_element_null_assign_rebind_releases_box) {
    expectClean(run("", R"BZL(
    var n := 0;
    for var k in 0..<200 do
      for var c: Object? in "abc" do c := null; n := n + 1; end for;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "600\n");
}

// 6. FIX-FORWARD (review rev-m45 of 6c3c6ca19, its rc01): an `Object?` local
// INITIALIZED with a class instance, rebound to a box, then to `null`. The
// null source is now box-release-eligible, so the box arm releases the
// displaced box at `o2 := null`; the §28.7 displaced-class pass
// (`disposeDisplacedOwnedClassLocal`) must not then dispose the same pointer
// as a class (§28.1 / §8.7: the box "carries no obligation"; §28.9 gives it
// its own release rule). heap-use-after-free on 6c3c6ca19 (clean on r30-c1,
// where the null source never armed the box arm for this local).
BEZEL_TEST(object_slot_null_rebind_leak_10035, class_initialized_object_local_box_rebound_to_null_releases_box_once) {
    expectClean(run(R"BZL(
  public class Foo
    public V: int;
    public constructor(v: int) V := v; end constructor;
  end Foo;
)BZL", R"BZL(
    var n := 0;
    for var k in 0..<200 do
      var o2: Object? := new Foo(k);
      o2 := 5;
      o2 := null;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "0\n");
}
