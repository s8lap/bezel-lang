// Codegen/disposal — a literal-initialised borrowing `Array<T>` local that is
// handed to a GENERIC callee, or looped over inside a capturing lambda, reclaims
// its backing at scope end (issue #10452, spec §28.3 / §28.9 / §28.11 / §14.1,
// v0.363).
//
// ROOT CAUSE (src/codegen/LlvmBackend_Setup.cpp, the borrow-escape walk).
// A `var fs: Array<T> := [ … ]` collection-literal local owns a fresh heap
// backing (bz_array_alloc). `Array<T>` is trivial-dispose — its `Dispose()` is a
// no-op (§28.9) — but the backing storage is "reclaimed with the instance"
// (§28.9 / §28.11) by a compiler-inserted scope-end `bz_array_free`. That
// reclaim is armed only when the walk that decides whether the local ESCAPES
// (`collectBorrowingArrayFreeEligible`'s `StringEscapeWalker`, borrowing-array
// mode) finds the local non-escaping; an escaping local keeps the conservative
// ESCAPE verdict, and its backing is never reclaimed.
//
// Two shapes reached that verdict for no reason the spec supports:
//
//   (a) the local is passed to a GENERIC callee. The walk's admission of a
//       plain (no-modifier) parameter position as a CALL-BOUNDED BORROW was
//       restricted, for a generic callee, to a formal declared a concrete
//       `string`. §28.3.4's parameter table reads a plain parameter as
//       "Borrowed (source: caller)" and §14.1 reads a generic method as an
//       ordinary method PER INSTANTIATION, so the plain parameter of the
//       instantiation is the same plain parameter the non-generic twin
//       declares — the genericity must not change the ownership. The
//       non-generic twin of the repro below was clean; the generic one leaked
//       its array AND every closure the array held.
//
//   (b) the local is captured by a lambda whose body LOOPS over it. Inside a
//       lambda body the walk's FINDING [1] rule ("a captured-local read always
//       escapes") applies, unless the read is a VALUE read — a read whose
//       result cannot carry the local's storage out of the lambda. The
//       for-in's ITERABLE position is such a read: the per-loop enumerator
//       borrows the backing, frees only its own struct, and dies with the
//       loop, inside the lambda body — nothing at that position can carry the
//       backing out. The walk admitted that only for a value-copy element
//       type, so a FUNCTION element (the issue's `Array<() -> int>`) kept the
//       conservative ESCAPE and the array leaked.
//
// Both verdicts were conservative in the LEAK direction only: the array's
// backing (and, through it, every closure the array co-owned per §28.11's
// element-slot policy) was never freed.
//
// THE BODY GATE on (a). The declared types alone do not make the argument
// call-bounded: an `Array<T>` carries no reference count, so a generic callee
// that STORES its formal (`this.Slot := xs;`, directly or by handing it on to
// a callee that does) keeps a bare alias of the backing, and the caller's
// scope-end free would leave that field dangling. The admission therefore also
// walks the callee's own body (the same escape walk, with the formal as its
// target) and admits only a callee that provably keeps nothing of the formal.
// The two ASan controls at the end of this file pin that gate: each is a
// use-after-free under the declared-types-only admission (the first round of
// this fix, REJECTED twice) and clean — leaking, as the base does — with it.
//
// Fails-without / passes-with: before the fix each program below LEAKS the
// array backing (and its closures), which runAotChecked's LeakSanitizer net
// turns into r.ran==false -> -999 (never a legal value). After the fix every
// allocation is freed exactly once (LSan-clean) and the program's value is
// returned. No double-free: the scope-end free is the array's own single
// reclaim, and the per-element disposer gives back exactly the reference the
// array's own element slot took.
//
// Spec: §28.3 (ownership of local variables, borrows and calls — a plain
// parameter is a borrow source; a call mints no reference for a scalar result),
// §28.3.4 (the parameter table: "Parameter p (no modifier) | Borrowed (source:
// caller)"), §28.9 (runtime-managed types; `Array<T>` is trivial-dispose and
// its backing is reclaimed with the instance), §28.11 (collection element
// ownership — the element slot policy: the collection owns a reference of its
// own on the element it stores, and the reader of a slot gets its own), §14.1
// (monomorphization: an instantiation of a generic declaration is the
// constructed member obtained by substituting type arguments). Spec revision
// v0.363.

#include <string>

#include "support/aot_support.hpp"   // runAotChecked — AOT + ASan/LSan oracle
#include "support/run_under_asan.hpp"  // runUnderAsanValue — the UAF controls
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's outcome under the checked oracle. A leak / double-free /
// use-after-free flips r.ran to false -> exitCode -999, distinct from any
// legal exit value.
struct ProgResult {
    bool ran = false;
    int exitCode = -999;
    std::string out;
};

ProgResult runProg(const std::string& src) {
    auto r = runAotChecked(src);
    ProgResult p;
    p.ran = r.ran;
    p.exitCode = r.ran ? r.exitCode : -999;
    p.out = r.stdoutText;
    return p;
}

// §28.9 / §28.11 / §28.3.4 / §14.1 (#10452): the issue's own repro (a) — a
// literal-initialised `Array<() -> int>` local handed to a GENERIC callee.
// `Count<() -> int>(fs)` borrows the array (§28.3.4), so the caller keeps it
// and reclaims its backing at its own scope end. Run(i) = 2 + i, so the sum
// over 0 ..< 200 is 20300.
// Before the fix: the array and every closure it held leak (-999).
BEZEL_TEST(codegen_array_literal_generic_callee_reclaim_10452,
           array_literal_fn_element_passed_to_generic_callee_reclaimed_spec_28_9) {
    std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Count<T>(xs: Array<T>): int "
        "    var r := 0; "
        "    for var x in xs do r := r + 1; end for; "
        "    return r; "
        "  end Count; "
        "  public static method Run(n: int): int "
        "    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1]; "
        "    return Count<() -> int>(fs) + n; "
        "  end Run; "
        "  public static method Main(): int "
        "    var sum := 0; "
        "    for var i in 0 ..< 200 do sum := sum + Run(i); end for; "
        "    Console.WriteLine(sum); return 0; "
        "  end Main; "
        "end Program;";
    auto p = runProg(src);
    BEZEL_EXPECT_TRUE(p.ran);
    BEZEL_EXPECT_EQ(p.exitCode, 0);
    BEZEL_EXPECT_EQ(p.out, std::string("20300\n"));
}

// §28.9 / §28.11 / §28.3 (#10452): the issue's own repro (b) — the same
// literal captured by a lambda whose body LOOPS over it. The for-in's
// enumerator borrows the backing and dies with the loop (§28.9 / §28.11), so
// the capture does not carry the backing out of the lambda, and the array
// reclaims its backing at the owner's scope end. Run(i) = 2i + 1, so the sum
// over 0 ..< 200 is 40000.
// Before the fix: the array and every closure it held leak (-999).
BEZEL_TEST(codegen_array_literal_generic_callee_reclaim_10452,
           array_literal_fn_element_looped_in_capturing_lambda_reclaimed_spec_28_11) {
    std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Run(n: int): int "
        "    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1]; "
        "    var body := lambda(): int => do "
        "      var r := 0; "
        "      for var f in fs do r := r + f(); end for; "
        "      return r; "
        "    end; "
        "    return body(); "
        "  end Run; "
        "  public static method Main(): int "
        "    var sum := 0; "
        "    for var i in 0 ..< 200 do sum := sum + Run(i); end for; "
        "    Console.WriteLine(sum); return 0; "
        "  end Main; "
        "end Program;";
    auto p = runProg(src);
    BEZEL_EXPECT_TRUE(p.ran);
    BEZEL_EXPECT_EQ(p.exitCode, 0);
    BEZEL_EXPECT_EQ(p.out, std::string("40000\n"));
}

// §28.9 / §28.11 / §28.3.4 / §14.1 (#10452): the ELEMENT-KIND twin of (a) —
// the same literal shape with `Array<int>` elements handed to the same generic
// callee. The generic-callee admission is about the ARGUMENT (the array), not
// about the element type, so the int-element array is reclaimed exactly as the
// function-element one is. Run(i) = 2 + i, so the sum over 0 ..< 200 is 20300.
// Before the fix: the array's backing leaks (-999).
BEZEL_TEST(codegen_array_literal_generic_callee_reclaim_10452,
           array_literal_int_element_passed_to_generic_callee_reclaimed_spec_28_9) {
    std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Count<T>(xs: Array<T>): int "
        "    var r := 0; "
        "    for var x in xs do r := r + 1; end for; "
        "    return r; "
        "  end Count; "
        "  public static method Run(n: int): int "
        "    var fs: Array<int> := [n, n + 1]; "
        "    return Count<int>(fs) + n; "
        "  end Run; "
        "  public static method Main(): int "
        "    var sum := 0; "
        "    for var i in 0 ..< 200 do sum := sum + Run(i); end for; "
        "    Console.WriteLine(sum); return 0; "
        "  end Main; "
        "end Program;";
    auto p = runProg(src);
    BEZEL_EXPECT_TRUE(p.ran);
    BEZEL_EXPECT_EQ(p.exitCode, 0);
    BEZEL_EXPECT_EQ(p.out, std::string("20300\n"));
}

// BOUNDARY CONTROLS (at most two; green on the base, which LEAKS these
// programs but reads live memory). They cannot be conformance-corpus cases:
// the corpus runner has no sanitizer, and the failure they guard against is a
// use-after-free that may still print the right value. Leak detection is OFF
// (`detect_leaks=0`): the caller's array legitimately stays alive here, and
// these rows assert only that it is not freed under the field that keeps it.
// Each program returns the value it read through the field AFTER the
// literal's scope ended (7), as its exit code.
//
// The wrong fix each one catches: admitting the generic callee from its
// DECLARED types alone (an array-backed formal and a scalar / `string`
// result) — the first round of this fix, which turned both programs into a
// heap-use-after-free (ASan exitcode 99 -> rc 1). The second control also
// catches a body walk that trusts the caller-side walks' call-bounded
// relaxation for an argument the callee hands ON (`this.Store(xs)` is a
// non-generic call, which those walks admit — the open #10754).
int runControl(const std::string& src, const char* tag) {
    return bezel::test::runUnderAsanValue(src, 7, tag,
                                          "detect_leaks=0:exitcode=99");
}

// §28.3 (a plain parameter is a borrow; a field-store of it keeps an alias,
// and an `Array<T>` has no reference count to take) / §28.9 / §14.1: a
// GENERIC callee that STORES its array formal into a field — the review's
// probe p18. The caller's literal must not be freed under the field.
BEZEL_TEST(codegen_array_literal_generic_callee_reclaim_10452,
           generic_callee_storing_array_formal_keeps_backing_alive_spec_28_3) {
    std::string src =
        "module M; "
        "import System; "
        "public class Holder "
        "  public Slot: Array<int> := [0]; "
        "  public method Keep<T>(xs: Array<int>): int "
        "    this.Slot := xs; "
        "    return 0; "
        "  end Keep; "
        "end Holder; "
        "public class Program "
        "  public static method MakeIt(h: Holder): int "
        "    var fs: Array<int> := [7, 8, 9]; "
        "    return h.Keep<int>(fs); "
        "  end MakeIt; "
        "  public static method Main(): int "
        "    var h := new Holder(); "
        "    var n := MakeIt(h); "
        "    return n + h.Slot[0]; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(runControl(src, "bezel_10452_store"), 0);
}

// §28.3 / §28.9 / §14.1: the same keep, one call further — the generic
// callee hands its formal ON to a non-generic method that stores it.
BEZEL_TEST(codegen_array_literal_generic_callee_reclaim_10452,
           generic_callee_forwarding_array_formal_to_storer_keeps_backing_alive_spec_28_3) {
    std::string src =
        "module M; "
        "import System; "
        "public class Holder "
        "  public Slot: Array<int> := [0]; "
        "  public method Store(xs: Array<int>): int "
        "    this.Slot := xs; "
        "    return 0; "
        "  end Store; "
        "  public method Keep<T>(xs: Array<int>): int "
        "    return this.Store(xs); "
        "  end Keep; "
        "end Holder; "
        "public class Program "
        "  public static method MakeIt(h: Holder): int "
        "    var fs: Array<int> := [7, 8, 9]; "
        "    return h.Keep<int>(fs); "
        "  end MakeIt; "
        "  public static method Main(): int "
        "    var h := new Holder(); "
        "    var n := MakeIt(h); "
        "    return n + h.Slot[0]; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(runControl(src, "bezel_10452_forward"), 0);
}

}  // namespace
