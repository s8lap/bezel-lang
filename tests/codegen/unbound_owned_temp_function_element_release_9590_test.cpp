// Codegen — #9590 / §28.3 K8 + §28.9 + §28.11 + §27.5, stdlib §4.6/§4.8
// (v0.360).
//
// THE ISSUE. §28.3 K8 discharges an unbound owned temporary "at the end of the
// full expression in which it is produced". When that temporary's ELEMENT type
// is a FUNCTION type, the discharge must ALSO give back the reference the
// collection co-owned for each slot (§28.11's *runtime-managed reference* row:
// a function type sits in the same row as `string`, whose borrowing-family
// column reads "shared references" — the collection owns a reference of its
// own on the element it stores, and the collection's free gives that reference
// back).
//
// The reclaim of a discarded `owned Array<(int) -> int>` temporary passed a
// NULL element disposer, so the slot's reference was stranded: the closure
// cell outlived the collection and its environment leaked — 14 400 B / 400
// allocations over 200 iterations — while the `Array<int>` twin was clean.
//
// THE ASYMMETRY THAT IDENTIFIES IT. The NAMED-LOCAL twin of the same
// producer — `var a := p.Mk();` — is CLEAN on the base: a named `owned
// Array<Fn>` local's scope-end release (the collection branch of the using
// disposal) already installs the function-element release thunk, gated on the
// SAME `isFunctionElementSlotPaired` predicate the reclaim reads. The
// defect was that the TEMPORARY path did not use it.
//
// THE FIX. One site: the unbound-owned-temporary reclaim now installs the
// function-element release thunk under that same predicate, so the temporary
// and the named local cannot drift. The reclaim's PER-ELEMENT DISCHARGE is
// withheld where the element slot ESCAPES to the caller (an element-returning
// terminal, the LINQ `ToDictionary`'s value column) — the same discipline the
// reclaim already carries for the Dictionary's value column — because
// releasing such a slot would free the cell under the caller.
//
// MEASURED on the base (r30-c1 @ ae33f48f1), 200 iterations,
// `bezelc --sanitize=address`:
//
//   shape                          Array<(int) -> int>     Array<int>
//   p.Mk().Count                       14 400 B / 400          0 B
//   var a := p.Mk(); a.Count              0 B                 0 B
//
// Every closure is built at run time (a capture-free lambda still allocates
// its env) and every row loops 200 times, so LSan sees the leak.
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double-free and a use-after-free all flip `r.ran`; stdout pins the values.
//
// KNOWN RESIDUAL (not fixed here, reported in the handback): an
// element-returning terminal on the temporary (`p.Mk().First()`) hands the
// caller the bare slot pointer, so the discharge must stay withheld there
// and the cell still leaks (the #6393 class: the sound remedy is minting the
// caller's +1 BEFORE the free and suppressing the consumer's mint).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The producer. `owned Array<(int) -> int>` — the array holds ONE closure,
// so the temporary's discharge has exactly one slot reference to give back.
const std::string kProducer =
    "public class Program\n"
    "  method Mk(): owned Array<(int) -> int>\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    var g := lambda(x: int) => x + 1;\n"
    "    arr.Add(g);\n"
    "    return arr;\n"
    "  end Mk;\n";

// The issue's DECISIVE repro, verbatim: the temporary of `p.Mk().Count` is
// discarded at the end of the full expression, and its element reference was
// stranded. 200 iterations, the program prints 200 (one element per array).
const std::string kCountProperty =
    "module M;\n" +
    std::string(kProducer) +
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      t := t + p.Mk().Count;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The METHOD-CALL twin of the property read: `p.Mk().Any()` is a real member
// call on the same discarded temporary (stdlib §4.4 declares `Count` as a
// PROPERTY of `Array`, so `Count()` does not compile — the member call form
// is `Any()`). It took a different code path in the reclaim, so it is pinned
// separately. 200 iterations, the program prints 200.
const std::string kAnyMethod =
    "module M;\n" +
    std::string(kProducer) +
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      t := t + (if p.Mk().Any() then 1 else 0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The DISCARD twin: `_ := p.Mk();` binds the temporary and drops it at the
// end of the enclosing scope — the other face of §28.3 K8's discharge.
const std::string kDiscardBinding =
    "module M;\n" +
    std::string(kProducer) +
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      _ := p.Mk();\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `for ... in` twin: the temporary is the ITERATION SOURCE, so the
// reclaim fires on the enumeration's receiver rather than on a terminal. The
// loop body READS the closure, so an over-eager discharge would show up as a
// use-after-free, not merely as a leak — the row covers both directions.
// 200 iterations, one call per iteration: the program prints 400.
const std::string kForInOverTemp =
    "module M;\n" +
    std::string(kProducer) +
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      for var g in p.Mk() do\n"
    "        t := t + g(1);\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The OVER-RELEASE guard: the SAME closure cell is stored in a NAMED array
// (`keeper`) AND in the discarded temporary, so the temporary's discharge must
// give back only ITS OWN slot reference — the named holder's reference must
// survive, or the read of `keeper[0](1)` is a use-after-free. It is the
// direction a plausible wrong fix (releasing the element unconditionally, or
// releasing it twice) fails in.
// The temporary takes the closure from `keeper`: a plain function-typed parameter
// may not be "stored into any collection" (§40.1, v0.388), and a function value
// read from a collection may (§39.1, *Provenance* clause 5).
// 200 iterations: 200 counts + 200 x (1 + 1) = 600.
const std::string kElementAlsoStoredElsewhere =
    "module M;\n"
    "public class Program\n"
    "  public static method MkWith(from: Array<(int) -> int>): owned Array<(int) -> int>\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    arr.Add(from[0]);\n"
    "    return arr;\n"
    "  end MkWith;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    using var keeper: Array<(int) -> int> := new Array<(int) -> int>();\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x + 1;\n"
    "      keeper.Add(g);\n"
    "      t := t + MkWith(keeper).Count;\n"
    "      t := t + keeper[0](1);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `for ... in` twin WITH A CAPTURE: the loop body builds a closure that
// captures the iteration variable and calls it inside the same iteration, so
// the closure READS the cell the temporary's discharge is about to give back.
// A discharge that fired too early would be a use-after-free here, not merely
// a leak — the row covers both directions of the same oracle.
// 200 iterations, one call per iteration: the program prints 400.
const std::string kForInOverTempWithCapture =
    "module M;\n" +
    std::string(kProducer) +
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      for var g in p.Mk() do\n"
    "        t := t + (lambda() => g(1))();\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

// The ASan leg reports the leak as a nonzero exit; the diagnostics carry the
// LSan summary. `runAotChecked` runs the program under ASan/LSan, so a leak
// (the bug), a double-free and a use-after-free all fail this helper.
void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro: the discarded temporary of `p.Mk().Count` must give the
// slot's reference back (§28.3 K8 + §28.11).
BEZEL_TEST(unbound_owned_temp_function_element_release_9590,
           count_property_on_a_discarded_owned_function_array_temp_releases_its_element_spec_28_11) {
    expectClean(kCountProperty, "200\n");
}

// The method-call twin of the same terminal on the same discarded temporary.
BEZEL_TEST(unbound_owned_temp_function_element_release_9590,
           any_method_on_a_discarded_owned_function_array_temp_releases_its_element_spec_28_11) {
    expectClean(kAnyMethod, "200\n");
}

// The discard twin: the temporary is bound and dropped at scope end.
BEZEL_TEST(unbound_owned_temp_function_element_release_9590,
           discard_binding_of_an_owned_function_array_temp_releases_its_element_spec_28_11) {
    expectClean(kDiscardBinding, "0\n");
}

// The `for ... in` twin: the temporary is the iteration source, and the loop
// body READS the closure (so an over-eager discharge is a use-after-free).
BEZEL_TEST(unbound_owned_temp_function_element_release_9590,
           for_in_over_a_discarded_owned_function_array_temp_releases_its_element_spec_28_11) {
    expectClean(kForInOverTemp, "400\n");
}

// The `for ... in` twin WITH A CAPTURE: the closure reads the cell the
// temporary's discharge gives back, so a discharge that fired too early would
// be a use-after-free here.
BEZEL_TEST(unbound_owned_temp_function_element_release_9590,
           for_in_over_a_discarded_owned_function_array_temp_with_a_capture_releases_its_element_spec_28_11) {
    expectClean(kForInOverTempWithCapture, "400\n");
}

// The over-release guard: the element is ALSO stored in a named holder, which
// must survive the temporary's discharge.
BEZEL_TEST(unbound_owned_temp_function_element_release_9590,
           element_also_stored_elsewhere_is_not_over_released_spec_28_11) {
    expectClean(kElementAlsoStoredElsewhere, "600\n");
}
