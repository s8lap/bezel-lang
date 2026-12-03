// Regression test for issue #10176 — a GENERIC iterator method (a `yield`
// generator) whose parameter is an `Array<T>` leaked the ARGUMENT ARRAY's
// backing on every call: 200 calls leaked 200 array backings.
//
// THE DEFECT (measured on r30-c1, ASan/LSan). §28.9 (v0.361): every heap
// object is disposed exactly once, and §28.11: the collection's backing storage
// is "reclaimed with the instance" by the compiler-inserted scope-end free. The
// caller's OWNED local `js: Array<int> := [7]` owns its backing and the
// compiler emits `bz_array_free(js)` at the `for`-body's scope end.
//
// The GENERIC callee's frame does NOT release the array — and neither does the
// NON-GENERIC twin's frame. `BEZEL_DUMP_IR=1` on the issue's own repro shows:
//
//   bz$iter$M.Program$Gen$Dispose      call void @free(ptr %0)        ← the frame
//   bz$M.Program$Main (GENERIC)        *** NO bz_array_free ***
//   bz$M.Program$Main (NON-GENERIC)     call void @bz_array_free(ptr %clit.arr, ptr null)
//
// ⇒ the defect is on the CALLER side: the scope-end reclaim of the array's
// backing never ARMED. §29.3 (v0.361): "The returned state machine holds its
// factory's plain arguments' borrows — the sources each contributes — until it
// completes or is disposed" — the frame holds a BORROW, never ownership, so the
// caller keeps the ownership and the scope-end free is the caller's to run.
//
// THE ROOT CAUSE (src/codegen/LlvmBackend_Setup.cpp). The scope-end reclaim of
// a borrowing-Array local is armed by the escape walk
// (`StringEscapeWalker`, `borrowingArrayMode`), whose call-bounded-borrow
// relaxation fires only when
//   (a) the callee is admitted by `plainBorrowAnalysisCallee` — a GENERIC
//       callee is admitted only when its declared result is a bare type
//       parameter / a scalar primitive / a runtime-managed `string`, and
//   (b) the formal passes `genericFormalAdmitted` — for a generic callee that
//       demands a concrete `string` formal.
// `IEnumerable<T>` is none of (a)'s result shapes and `Array<T>` is not (b)'s
// formal shape, so the argument was a conservative ESCAPE: the local was
// excluded from `borrowingArrayFreeEligible_` and its `bz_array_free` never
// armed. The NON-GENERIC twin passes both gates, which is why it is clean.
//
// THE FIX admits the one generic callee whose plain parameter is provably a
// borrow: a generic method whose declared result is a SYNCHRONOUS
// deferred-activation FRAME. §29.3 / §29.4 / §29.7 bound the frame's hold of
// its factory's plain arguments to the frame's life, and §28.3's *Frame locals*
// rule bounds that life by the source's scope — so the argument is a
// CALL-BOUNDED borrow there exactly as at the non-generic iterator twin
// (§28.3.4: a plain parameter is a borrow, whatever the callee's genericity).
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer pass
// over the GENERATED code and LeakSanitizer at exit. Every row asserts the
// program's own output AND its exit code AND that LeakSanitizer counted
// nothing, so a silent zero-fill cannot pass. Every row LOOPS (200 iterations
// inside the program), so the per-call leak cannot hide under the sanitizer's
// noise.
//
// ROWS (all RED on the base, GREEN with the fix).
//   Row 1 — the ISSUE'S OWN REPRO: a generic `Gen<T>(xs: Array<T>, t: T):
//           IEnumerable<T>`, the caller-owned `Array<int>` local passed to it,
//           200 iterations. RED on the base: 35024 B / 398 allocations leaked.
//   Row 2 — the same shape with `T = string` (`Array<string>`): the paired
//           per-element release of the string elements rides on the same
//           scope-end free, so the row pins that the whole free fires.
//           RED on the base: 48000 B / 400 allocations leaked.
//   Row 3 — the EARLY-BREAK shape: the for-in breaks after the first element,
//           so the frame is ABANDONED mid-enumeration and §29.7's disposal
//           runs before the caller's scope end. The reclaim must still be
//           armed, and it must not run while the frame still borrows the
//           array (a heap-use-after-free, not a leak).
//           RED on the base: 35200 B / 400 allocations leaked.
//   Row 4 — the NEVER-YIELDS shape: the generator's body is a `yield break`,
//           so the frame completes without producing an element.
//           RED on the base: 35200 B / 400 allocations leaked.
//
// The NON-GENERIC twins of rows 1 and 2 are green on the base and on the fix;
// they are the corpus candidates (the spec sentence decides them, and a corpus
// case cannot express a leak check).
//
// per §28.9, §28.11, §29.3, §29.4, §29.7, §28.3, §28.3.4 (issue #10176)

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
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// ── Row 1 (§28.9 / §28.11 / §29.3): the ISSUE'S OWN REPRO. A generic
// generator takes the caller-owned `Array<int>` local as a plain parameter and
// yields its first element; the caller consumes it 200 times, one array per
// iteration.
//
// RED on the base: the array's backing is reclaimed by nobody — 35024 B / 398
// allocations leaked over the 200 iterations.
BEZEL_TEST(generic_iterator_array_param_leak_10176,
           generic_iterator_array_param_reclaims_the_argument_backing_spec_28_9) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  public static method Gen<T>(xs: Array<T>, t: T): IEnumerable<T> "
        "    yield return xs[0]; "
        "  end Gen; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var js: Array<int> := [7]; "
        "      for var w in Gen<int>(js, 1) do total := total + w; end; "
        "    end; "
        "    Console.WriteLine(total.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "1400\n");
}

// ── Row 2 (§28.9 / §28.11 / §29.3): the SAME shape with the type argument
// bound to `string`, so the array is an `Array<string>` whose backing co-owns
// a +1 per element (§28.11's runtime-managed-reference row). The scope-end
// free gives those references back too, so the row pins that the whole free
// fires and not only the backing.
//
// RED on the base: 48000 B / 400 allocations leaked over the 200 iterations.
BEZEL_TEST(generic_iterator_array_param_leak_10176,
           generic_iterator_string_element_array_reclaims_the_argument_backing_spec_28_9) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  public static method Gen<T>(xs: Array<T>, t: T): IEnumerable<T> "
        "    yield return xs[0]; "
        "  end Gen; "
        "  public static method Main(): int "
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      var js: Array<string> := [\"a\"]; "
        "      for var w in Gen<string>(js, \"b\") do n := n + 1; end; "
        "    end; "
        "    Console.WriteLine(n.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

// ── Row 3 (§28.9 / §29.7 / §28.3): the EARLY-BREAK shape. The for-in breaks
// after the first element, so the generator's frame is ABANDONED mid-
// enumeration: §29.7's disposal runs at the break, BEFORE the caller's scope
// end. The reclaim must still be armed — and it must not run while the frame
// still borrows the array, which would be a heap-use-after-free rather than a
// leak.
//
// RED on the base: 35200 B / 400 allocations leaked over the 200 iterations.
BEZEL_TEST(generic_iterator_array_param_leak_10176,
           generic_iterator_early_break_still_reclaims_the_argument_backing_spec_29_7) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  public static method Gen<T>(xs: Array<T>, t: T): IEnumerable<T> "
        "    yield return xs[0]; "
        "    yield return xs[0]; "
        "  end Gen; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var js: Array<int> := [7, 8, 9]; "
        "      for var w in Gen<int>(js, 1) do "
        "        total := total + w; "
        "        break; "
        "      end; "
        "    end; "
        "    Console.WriteLine(total.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "1400\n");
}

// ── Row 4 (§28.9 / §29.7 / §29.4): the NEVER-YIELDS shape. The generator's
// body is a `yield break`, so the frame completes without producing an
// element — the completion path, not the abandonment path. The argument array
// is still the caller's to reclaim.
//
// RED on the base: 35200 B / 400 allocations leaked over the 200 iterations.
BEZEL_TEST(generic_iterator_array_param_leak_10176,
           generic_iterator_that_never_yields_still_reclaims_the_argument_backing_spec_29_4) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  public static method Gen<T>(xs: Array<T>, t: T): IEnumerable<T> "
        "    yield break; "
        "  end Gen; "
        "  public static method Main(): int "
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      var js: Array<int> := [7]; "
        "      for var w in Gen<int>(js, 1) do n := n + 1; end; "
        "    end; "
        "    Console.WriteLine(n.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "0\n");
}

}  // namespace
