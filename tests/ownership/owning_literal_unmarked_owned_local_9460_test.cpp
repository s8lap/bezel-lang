// Spec-derived regression tests for issue #9460: an owning-collection
// LITERAL admitted an UNMARKED named owned local as an element, and the
// source binding was NOT consumed — so the binding's own scope-end free and
// the collection's cascade disposed the same object twice.
//
// THE DEFECT (MEASURED on r30-c1 @ ad758caf3, `scripts/agent_check.sh --probe
// --asan`): the `using var` spelling
//
//   var p := new Pt(1);
//   using var arr: OwningArray<Pt> := [p];
//
// COMPILES and is a heap-use-after-free under ASan —
// "ERROR: AddressSanitizer: heap-use-after-free … #1 bz$elemDispose bezel":
// the collection's cascade disposes the element `p`, and `p`'s own scope-end
// free disposes it again. The issue's own repro (the `Take(move arr)`
// spelling) was REFUSED on the base with §28.8's "a borrow cannot be passed
// where an `owned` value is required", because the literal local was
// classified Borrowed — the #8498 narrowing (`c981dca84`) asks whether the
// owning slot really consumes the element, and its answer for an unmarked
// named owned local was "no", because the compiler did not implement the
// consume.
//
// THE SPEC (v0.360) — the element position IS a consuming sink:
//
//   §28.3.4, the producers table, the owned-local-read row: "Local-variable
//   read `x` where `x` is owned … **Classified by the position the read
//   appears in** … In an **owned-consuming position**, the read transfers
//   ownership out of `x` and `x` takes the consume table's post-state".
//
//   §28.3, the consume table, row K3.1: "store into an `owned` field or
//   **owning-collection slot**, including through a `set(owned)` accessor |
//   none — the declared slot announces (**marker-free**) | **moved-from** —
//   a later read is an error until reassigned".
//
//   §15.4: "For owning targets, the literal's element expressions **must
//   produce owned values**; **ownership transfers from each expression into
//   the constructed collection**." and resolution 3: "an element **consumed
//   by an owned ingress position inside the literal** leaves the aggregate at
//   construction — the owning collection's cascade owns it".
//
//   §28.11, the element-slot policy: the owning family's slots are OWNED —
//   "every ingress member takes ownership, and the collection's `Dispose()`
//   cascades through every element" — so once the slot has consumed the
//   element, the collection's cascade is its ONLY disposer.
//
// => `var arr: OwningArray<Pt> := [p];` CONSUMES `p`: `p` is moved-from (a
// later read of it is an error), the collection owns the element, and the
// collection's cascade disposes it exactly once.
//
// ORACLES. Both rows use `runAotChecked` — the strict oracle (fork-isolated
// compile + link + native exec) with the generated-code ASan leg
// (`opts.sanitizeAddress = true`), so a double free or a leak in the
// generated code fails the row. The programs repeat the transfer 200 times,
// so a per-iteration leak is visible to LeakSanitizer.
//
// ROW 1 is the issue's LITERAL REPRO (the `using var` spelling) — RED on the
// base: it compiles and aborts with an ASan heap-use-after-free.
// ROW 2 is the issue's `Take(move arr)` spelling — RED on the base too: the
// base REFUSES it with §28.8's borrow diagnostic, so the row's "it ran and
// printed 200" expectation fails.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The element type: a class with a destructor-bearing shape (a non-trivial
// dispose class, §28.9), so the owning collection's cascade really disposes
// the element and the double free is visible.
constexpr const char* kTypes =
    "interface IRank method Rank(): int; end IRank; "
    "class Pt: IRank "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "  public method Rank(): int return v; end Rank; "
    "end Pt; ";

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

std::string program(const char* members, const char* body) {
    return std::string("module M; import System; ") + kTypes +
           "public class Program " + members +
           "  public static method Main(): int " + body +
           "  end Main; "
           "end Program;";
}

}  // namespace

// ROW 1 — the issue's literal repro: the `using var` spelling. The owning
// slot CONSUMES the unmarked named owned local, the collection owns the
// element, and the collection's cascade is its only disposer.
//
// RED on the base: the program compiled and aborted with an ASan
// heap-use-after-free (the collection's cascade and the local's own scope-end
// free disposing the same element).
BEZEL_TEST(ownership_owning_literal_unmarked_owned_local_9460,
           using_var_literal_consumes_named_owned_local_spec_28_3_4) {
    auto r = runAotChecked(program(
        "",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var p := new Pt(1); "
        "      using var arr: OwningArray<Pt> := [p]; "
        "      acc := acc + arr.Count; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "200\n");
}

// ROW 2 — the issue's other spelling: the literal local is moved into an
// `owned` sink, which the base refused (the literal local was classified
// Borrowed, because the owning slot did not consume the element).
//
// RED on the base: the program was REJECTED at compile time with §28.8's
// "a borrow cannot be passed where an `owned` value is required".
BEZEL_TEST(ownership_owning_literal_unmarked_owned_local_9460,
           literal_local_moved_into_owned_sink_spec_28_3_4) {
    auto r = runAotChecked(program(
        "  public static method Take(x: owned OwningArray<Pt>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var p := new Pt(1); "
        "      var arr: OwningArray<Pt> := [p]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "200\n");
}
