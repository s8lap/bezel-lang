// fix #10735 (stdlib §5 / §9.6 / §4.6, v0.361): a stdlib §5 `SelectMany`
// selector that returns a `string` — which IS an `IEnumerable<char>` —
// SEGFAULTed in the flatten trampoline, and the flattened element was typed
// as the SOURCE's element type instead of `char`.
//
// THE DEFECT (CODEGEN). stdlib §5 declares
// `public method SelectMany<U>(selector: (T) -> IEnumerable<U>): IEnumerable<U>;`
// and stdlib §9.6 declares `public class String: IEnumerable<char>, …` — so a
// `string` is a legal inner sequence, and §14.5 phase 2 binds U to `char`.
//
// The §5 flatten trampoline (`Emitter::buildSelectManyTrampoline`, the
// `void*(closure, elem)` the runtime calls per upstream element) has FOUR
// modes, all chosen at COMPILE time from the selector's result type: a
// `Range<T>` VALUE (struct-return ABI), a lazy LINQ chain (handed back
// unchanged), an `IGrouping<TKey,U>` (its element array is read out), and —
// the default — a concrete collection, wrapped as an array header
// (`bz_lazy_from_array`). A `string` matched NONE of them (a `string` is a
// PRIMITIVE, not the lazy sentinel; not a Range; not a grouping), so it fell
// into the default arm and was wrapped AS AN ARRAY.
//
// The two representations are not compatible: a `bz_string_struct` is
// { void* data; int64_t len; int8_t width; } — the code-point count and the
// PER-STRING storage width (1, 2 or 4 bytes per code point, spec §4.6) —
// where a `bz_array_t` is { void* vtable; void* type_desc; void* data;
// int64_t count; int64_t capacity; … }. So the lazy read the string's WIDTH
// byte as the element pointer and its ABSENT count field as the element
// count, and the drain copied from a garbage pointer: the SIGSEGV.
//
// MEASURED on this branch's base (issue #10735's repro, verbatim):
//
//   var a: Array<int> := [3, 1, 2];
//   using var b := a.SelectMany(lambda(x: int) => "s");
//
// compiled with NO diagnostic (rc=0) and the program died with SIGSEGV
// (rc=139) at the enumeration.
//
// THE FIX. The trampoline materializes the string's CODE POINTS — the
// mechanism the compiler already has for a `string` RECEIVER
// (`lowerToLazyEnumerator`'s `string` arm, fix #1220): `bz_str_to_char_array`
// (a fresh `bz_array_t*`, elem_size = 4, one i32 code point per slot) then
// `bz_lazy_from_owned_array` (owning: the lazy frees it at dispose). The
// element is a `char` — a 32-bit code point (§4.6 / #1220), NOT the string's
// per-string storage width, which is invisible at the language level. The
// selector's `string` is the CLOSURE's return and carries +1 (§28.9 / §27.5),
// so the trampoline gives that reference back once the code points are
// copied.
//
// THE SECOND DEFECT (SEMA, the same issue). The result-element read in
// `typeLinqOperator` read only `genericArgs[0]`, which a `string` does not
// carry, so the flattened element stayed at the SOURCE's element type
// (`int`) instead of `char` (§14.5 phase 2). The read now goes through the
// SHARED recognizer (`linqSourceElementType` — the one the return-slot
// judgment and the lambda-parameter seeding read), so the two cannot drift.
//
// THE ROWS. The issue's own repro (the lambda spelling), the CAPTURED-STRING
// spelling of the same defect, and the BOUNDARY CONTROL — the issue's shape
// in its ADMITTED form, over a COMPUTED string (a +1 producer, so the
// trampoline's give-back is exercised), still flattening, with nothing
// leaking over 200 iterations. The boundary control is the check a
// conformance corpus case cannot express (an ASan/LSan leg over a loop), so
// it is a gtest row; it is RED under a plausible wrong fix — one that
// materializes the code points but forgets to give the selector's `string`
// back, or one that wraps the materialized array as a BORROWING source —
// because then the row's leak oracle fails.
//
// THE ADMITTING TWINS — the inner sequences the §5 formal admits (the
// `Array<string>` inner, the projection over the flattened result) — are
// base-green controls, so they are NOT gtest rows: they are left for the
// conformance corpus under `<scratch>/probes/corpus-candidates/`, with the
// deciding sentences.
//
// NOT IN THIS SUITE: the `LinkedList<U>` inner (`List<T>` is not a Bezel
// type — stdlib §4.6 reserves the name) and the USER-CLASS inner. Both are
// the #775 family (the same trampoline, a non-lazy `IEnumerable` that is
// neither an array nor a lazy chain) and both are broken BEFORE this fix and
// AFTER it — the inner yields nothing (`LinkedList<int>`) or crashes
// (`LinkedList<string>`). They are reported as issue material, not fixed
// here; and a fresh inner collection leaks anyway (#7184, open).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

}  // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S OWN REPRO, verbatim: on the base it compiled clean and the
// program SEGFAULTED (rc=139) at the enumeration. Now the `string` inner
// flattens to its CODE POINTS — one `char` per code point of the string,
// three upstream elements times the string's one code point.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_selectmany_string_inner_10735,
           selectmany_string_selector_flattens_spec_9_6) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.SelectMany(lambda(x: int) => "s");
    for var s in b do
      Console.WriteLine(s);
    end for;
    return 0;
  end Main;
end Program;
)");
    didNotCrash(r, 0, "s\ns\ns\n");
}

// ---------------------------------------------------------------------------
// THE CAPTURED-STRING spelling of the same defect: the selector returns a
// CAPTURED string, whose reference the capture cell co-owns (§27.5 / §28.9)
// while the closure mints the caller's own (+1) — the one the trampoline
// gives back. On the base this SEGFAULTED (rc=139) too.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_selectmany_string_inner_10735,
           selectmany_captured_string_selector_flattens_spec_9_6) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var cap := "cap";
    using var b := a.SelectMany(lambda(x: int) => cap);
    for var c in b do
      Console.WriteLine(c);
    end for;
    return 0;
  end Main;
end Program;
)");
    // Three upstream elements, each flattening the captured string's three
    // code points.
    didNotCrash(r, 0, "c\na\np\nc\na\np\nc\na\np\n");
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL: the issue's shape in its ADMITTED form, over a
// COMPUTED string (a +1 producer, so the trampoline's give-back is
// exercised), still flattening, and nothing leaking over 200 iterations.
// RED under a plausible wrong fix: one that materializes the code points but
// forgets to give the selector's `string` back (a leak), or one that wraps
// the materialized array as a BORROWING source (a leak).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_selectmany_string_inner_10735,
           selectmany_string_selector_leaks_nothing_over_200_iterations) {
    auto r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total += Step();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
  public static method Step(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.SelectMany(lambda(x: int) => "s" + "x");
    var n := 0;
    for var c in b do
      n += 1;
    end for;
    return n;
  end Step;
end Program;
)");
    // 200 iterations; each flattens "sx" (two code points) over three
    // upstream elements -> six code points per iteration.
    didNotCrash(r, 0, "1200\n");
    assertNoLeak(r);
}
