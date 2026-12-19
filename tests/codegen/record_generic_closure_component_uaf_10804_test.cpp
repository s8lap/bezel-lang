// Regression test for issue #10804 — a GENERIC record holding a closure
// (`record R<T> public v: T; constructor(v: T) this.v := v;` at
// `new R<() -> long>(lambda() => 5L)`, then `r.v()`) was a heap-use-after-free:
// the component's slot held a BARE ALIAS of the construction site's producer
// cell, whose only owner was that site's statement temp — released at the end
// of the construction statement, while the record still named the cell. The
// next read of the component then retained a FREED cell.
//
// THE DEFECT (measured on the base, r30-c1 @ abeb33b5e, with the AddressSanitizer
// pass over the GENERATED code — the issue's own repro, `d_rec_once.bzl` from
// the R47 review rev-staging-reds):
//
//   ==3492129==ERROR: AddressSanitizer: heap-use-after-free on address ...
//   freed by thread T0 here:
//       #1 bz_closure_release build/../src/runtime/bezel_runtime_refcounting.cpp:1048
//   previously allocated by thread T0 here:
//       #0 ... in calloc
//       #1 ... in main
//   SUMMARY: AddressSanitizer: heap-use-after-free ... in main
//
// The base's IR for the construction (`bz$M.C$Main`, `BEZEL_DUMP_IR=1`):
//
//   %9 = calloc(i64 1, i64 64)          ; the closure cell, rc = 1
//   store ptr %9, ptr %7                 ; the statement temp (the producer's +1)
//   store ptr %9, ptr %6                 ; the constructor's parameter slot (an alias)
//   store ptr %18, ptr %17               ; THIS.v := v   <-- the COMPONENT STORE: NO retain
//   ...
//   %proto.tmp = load ptr, ptr %7
//   call void @bz_closure_release(ptr %proto.tmp)   ; rc 1 -> 0: the cell is FREED
//
// and the read `r.v` in the loop body then did `bz_closure_retain` on that
// freed cell.
//
// THE ROOT CAUSE. Two halves of one pair, both missing on the base:
//
//   * the TAKE half: the store into the record's component took NO reference
//     of its own. `isTypeParamFunctionFieldLvalue` (the CLASS twin's
//     generic-`T` field lvalue) ends in `isClassFieldStorageLvalue`, which
//     admits a CLASS parent only — a record's component was therefore never
//     a `lowerClosureFieldStore` target, and the store stayed a bare
//     `CreateStore`;
//   * the DISCHARGE half: the record local's scope-end `recordClosureFields`
//     release was never registered, because the closure release's ownership
//     proof (`recordCtorOwnsFnComponents`) DECLINED a component whose
//     declared type is a BARE TYPE PARAMETER ("cannot be classified here …
//     Fail closed: DECLINE") — the binding was not read at that walk.
//
// §28.3's *Set-erasing positions* (v0.363) is what makes the shape LEGAL at
// all: "a … record component … whose declared, pre-substitution type … is a
// bare type parameter, at an instantiation substituting a function type … is a
// set-erasing position … at every set-erasing position a function value with
// a non-empty source set is rejected, and a capture-free one is admitted" —
// so the capture-free `lambda() => 5L` is admitted at the set-erasing
// component, unlike the SPELLED-OUT twin (`record R public v: () -> long;
// constructor(v: () -> long) this.v := v;`), which §28.14's call-bounded
// default REJECTS ("parameter `v` is call-bounded; declare it `scoped` to
// store it"). The generic record admits a store the spelled-out type refuses,
// so it must be SOUND.
//
// THE FIX. §28.9's *Held while referenced* (v0.363): "a runtime-managed value
// is not reclaimed while any live location refers to it — … whatever that
// location's declared type". The component IS such a live location, so its
// slot holds a reference of its own:
//
//   * the TAKE half: `isTypeParamFunctionFieldLvalue` (the CLASS twin's
//     generic-`T` field lvalue) is WIDENED to the RECORD component — the same
//     exclusions, the RECORD parent, no NEW shape predicate — so the store is
//     a `lowerClosureFieldStore` target, which retains the new value — the
//     component's count is independent of the constructor parameter's (§28.14:
//     a plain parameter is a borrow, +0 on entry);
//   * the DISCHARGE half: `recordCtorOwnsFnComponents` now READS the
//     component's binding at the instantiation (the caller installs the
//     instantiation's substitution around that walk), so a bare-type-parameter
//     component bound to a function type is classified instead of declined,
//     and the record local's scope-end `recordClosureFields` release — the
//     discharge point for a record, which has no disposer (§9.7) — is
//     registered and gives the component's reference back.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED code and LeakSanitizer at exit. The row asserts the
// program's own output AND its exit code AND that NEITHER sanitizer fired: a
// fix that merely turned the use-after-free into a leak would fail the row
// (the LEAK COUNT check), and a fix that released the component too early
// would fail with a use-after-free instead of passing. The program LOOPS (200
// constructions inside the loop), so a per-construction leak cannot hide under
// the sanitizer's noise.
//
// ROW. The issue's own repro — the generic record with a declared constructor,
// constructed from a lambda at a function-type substitution and read through
// its component. RED on the base (heap-use-after-free), GREEN with the fix.
//
// per §28.9, §28.3, §28.14, §9.7, §14.1 (issue #10804)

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
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// The ISSUE'S OWN REPRO (§28.9 / §28.3 / §28.14 / §9.7): a GENERIC record
// whose component is declared at a bare type parameter, constructed from a
// capture-free lambda at a function-type substitution (the §28.3 set-erasing
// position), and read through the component.
//
// The construction is INSIDE the loop (200 of them), so the row pins BOTH
// halves of the ownership pair: the component's reference must be TAKEN at
// the store (otherwise the cell dies with the construction statement's temp —
// the use-after-free) and GIVEN BACK at the record's scope end (otherwise
// every construction leaks its 64-byte cell).
BEZEL_TEST(record_generic_closure_component_uaf_10804,
           issue_repro_200_iterations_read_the_component_without_a_use_after_free) {
    const std::string src =
        "module M; "
        "record R<T> "
        "  public v: T; "
        "  public constructor(v: T) "
        "    this.v := v; "
        "  end constructor; "
        "end R; "
        "class C "
        "  public static method Main(): int "
        "    var tot := 0L; "
        "    for var i in 0..<200 do "
        "      var r := new R<() -> long>(lambda() => 5L); "
        "      tot := tot + r.v(); "
        "    end for; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end C;";
    expectClean(runAotChecked(src), 0, "1000\n");
}
