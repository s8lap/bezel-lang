// fix #9998 (§28.9 / §9.7 / §28.11, v0.361): a function value read out of a
// paired `Array<Fn>` slot by a BUILTIN CALL (`FirstOrNull()` and its siblings)
// took NO reference of its own, so the local that took it named the SLOT's
// reference and the array's `Clear()` freed the closure under the local — a
// heap-use-after-free.
//
// THE DEFECT. §28.11's element-slot policy puts a function type in the
// *runtime-managed reference* row: the slot "stores the reference", and the
// collection gives it back when the slot goes away (its `Clear`, an overwrite,
// its free). §28.9: a function value is runtime managed "regardless of
// whether they capture", and §9.7 gives a runtime-managed value "unbounded
// lifetime by construction" — so a READ-OUT COPY has to take a reference of
// its OWN. The `string` row's read-out already does (#8268) and the INDEXER
// read `a[i]` of an `Array<F>` has always done (the local bound from it is an
// OWNED ALIAS — it takes its own reference at the bind and gives it back at
// its scope end). The §5 ELEMENT-ACCESS CALL spellings did not: the local
// bound from `a.FirstOrNull()` named the slot's reference.
//
// MEASURED on the base (r30-c1 @ 7e4d80478), the issue's own repro verbatim,
// `--sanitize=address`, 200 iterations:
//   "ERROR: AddressSanitizer: heap-use-after-free ... READ of size 8",
//   freed by `bz_closure_release` <- `bz$fnElemRelease` <-
//   `bz_array_clear_disposing` (the array's `Clear()`).
// The program's own output was correct (19900) — only the memory was not.
//
// THE FIX. The builtin element-access CALL is classified as the BORROWED
// READ the indexer read already is: a local bound from one takes a reference
// of its own at the bind (`collectClosureReleaseEligible`'s alias arm,
// `closureAliasOwned_`) and gives it back at its scope end. The receiver must
// be the built-in collection whose element slot is PAIRED
// (`isFunctionElementSlotPaired` — the same predicate the store's take and
// the release's give-back read), so the read cannot disagree with them.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (the lane
// contract's rule for disposal / ownership work). Every row asserts the
// program's own stdout and exit code as well as the leak count, so a silent
// zero-fill cannot pass, and the program LOOPS 200 times (the issue's own
// repro) so neither the use-after-free nor a leak can hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the
// heap-use-after-free) and GREEN with the fix.
//
// NOT IN SCOPE (measured, reported in the handback, not pinned here): the
// LINQ-CHAIN spelling (`a.Where(pred).First()` — the receiver of `First` is
// the query, not the array), the GENERIC spelling (a generic method's body
// is analysed before the type argument is substituted), the `case`-BINDING
// spelling, and the `Dictionary` value slot (lane A's own rule).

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// THE ISSUE'S OWN REPRO, verbatim (issue #9998): a function value read out
// of a paired `Array<Fn>` slot by `FirstOrNull()`, bound to a local, and the
// array then gives its slot reference back (`Clear()`).
//
// The lambda captures the loop variable `i`, so each iteration's closure is
// its own cell and the sum is 0 + 1 + ... + 199 = 19900.
//
// RED on the base: heap-use-after-free (the closure freed by the array's
// `Clear()` under the local). GREEN with the fix.
BEZEL_TEST(array_fn_builtin_read_retain_9998,
           array_fn_first_or_null_read_takes_its_own_reference_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      var q := a.FirstOrNull(); "
        "      a.Clear(); "
        "      if q <> null then t := t + q!(); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// THE NON-NULLABLE TERMINAL TWIN: `First()` returns the element at its
// function type (not `Fn?`), so the local that takes it is admitted by the
// other alias arm — the same read-out copy, the same rule.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(array_fn_builtin_read_retain_9998,
           array_fn_first_read_takes_its_own_reference_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      var q := a.First(); "
        "      a.Clear(); "
        "      t := t + q!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// THE INDEX FORM TWIN: `ElementAt(0)` reads the element out of the same slot
// by position. It is the third spelling of the one read-out copy.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(array_fn_builtin_read_retain_9998,
           array_fn_element_at_read_takes_its_own_reference_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      var q := a.ElementAt(0); "
        "      a.Clear(); "
        "      t := t + q!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

}  // namespace
