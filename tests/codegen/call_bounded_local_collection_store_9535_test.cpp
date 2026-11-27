// Codegen — issue #9535: a call-bounded callback stored into a PURELY LOCAL
// collection of the CALLEE stranded the CALLER's closure cell — 64 B per
// call, 12800 B over 200 calls.
//
// THE RULE. §28.14 (v0.360) makes a PLAIN (non-`scoped`) function-typed
// parameter CALL-BOUNDED: "the callee receives the callback for the duration
// of the call only", and the callee may not keep it past the call. §28.11
// (v0.360) "Collection element ownership" *The element slot policy* puts a
// FUNCTION type in the *runtime-managed reference* row — with `string` and
// `Type` — whose borrowing-family column reads "shared references": the
// store "stores the reference" — the collection owns a reference of ITS OWN
// on the element it stores — and the operations table gives that reference
// back when the slot goes away (the collection's `Dispose()`, `Remove`,
// `RemoveAt`, `Clear`). §28.9 (v0.360) puts the function value itself in the
// runtime-managed tier, whose heap-allocated closure object is
// reference-counted and discharged EXACTLY ONCE, by the holder of the
// reference.
//
// THE STORE IS A PAIR, SO THE CALLER KEEPS ITS OWN REFERENCE. The slot
// takes a reference of the collection's own and the collection's free gives
// it back; the callee never takes over the CALLER's reference. And when the
// collection is a LOCAL of the callee it is disposed at the callee's scope
// end — INSIDE the call — so the reference it holds is given back before the
// call returns. §28.14's call-bounded default therefore holds, and the
// CALLER's own +1 on the closure cell is the caller's to release at its
// scope end.
//
// ROOT CAUSE (measured, not assumed). The collection's slot DOES take its
// own reference (the #9104 take) and the collection's free DOES give it
// back; what was missing was the CALLER's own reference. The escape walker
// (`ClosureEscapeWalker`, src/codegen/LlvmBackend_Setup.cpp) classified the
// caller's argument read as an ESCAPE, because the callee-body walk
// (`FormalInvocationOnlyWalk`, src/codegen/LlvmBackend_Calls2.cpp) failed
// closed on the store — its ALIAS discipline admits only an invocation or a
// forward to another call-bounded position. An escape withholds the local's
// scope-end `bz_closure_release`, so the caller's own +1 was stranded: the
// closure cell (64 B) leaked per call.
//
// MEASURED on the base (r30-c1, `bezelc --sanitize=address`, LSan on, 200
// iterations), all four spellings of the same sink:
//   `arr.Add(g);`                        (the DIRECT spelling)
//   `arr.Add((if true then g else g));`  (the ALL-BORROW spelling)
//   `var h := g; arr.Add(h);`            (the ALIAS spelling)
//   `var arr: Array<(int) -> int> := [g];` (the LITERAL spelling)
//     -> "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."
//
// Every program runs its body 200 times under runAotChecked (generated-code
// AddressSanitizer + LeakSanitizer), so a leak (the bug), a double-free and
// a use-after-free all flip `r.ran`; stdout pins the values.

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

// THE ISSUE'S REPRO, VERBATIM: a caller-owned closure local passed BY VALUE
// to a user method whose PLAIN (non-`scoped`) function-typed parameter is
// stored into a PURELY LOCAL collection of the callee.
//
// RED on the base: 64 B leaked per iteration (200 iterations ⇒ 12800 B in
// 200 allocations). GREEN with the fix: prints 0, exits 0, leaks nothing.
const char* kDirectLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    arr.Add(g);\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The ALL-BORROW spelling: the same program with a local bound from an
// all-borrow conditional over the parameter. Neither arm of the merge is a
// +1 producer, so the merge holds no reference of its own (§28.3.4's meet:
// borrowed ⊓ borrowed = borrowed) — it is a BORROW of the callback, and the
// local names the same callback.
//
// RED on the base for the same reason (12800 B / 200 allocations). GREEN
// with the fix.
const char* kAllBorrowLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    var f := (if true then g else g);\n"
    "    arr.Add(f);\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The ALIAS spelling: §28.14 (v0.360) admits "bound to locals" among the
// uses of a call-bounded callback, so `var h := g;` in the callee is a
// legal use — and the store of that alias into the local collection is the
// same sink. MEASURED on the base: 12800 B / 200 allocations.
//
// RED on the base. GREEN with the fix.
const char* kAliasLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    var h := g;\n"
    "    arr.Add(h);\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The LITERAL spelling: the same sink reached through a collection LITERAL
// — the new local collection is created holding the callback. MEASURED on
// the base: 12800 B / 200 allocations.
//
// RED on the base. GREEN with the fix.
const char* kLiteralLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [g];\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// THE REGRESSION ROW: the issue's repro, verbatim, in a 200x loop.
//
// RED on r30-c1: "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200
// allocation(s)." GREEN with the fix: prints 0, exits 0, leaks nothing.
BEZEL_TEST(call_bounded_local_collection_store_9535,
           direct_store_of_a_call_bounded_callback_into_a_local_collection_spec_28_14) {
    expectClean(runAotChecked(kDirectLocalCollectionStore), 0, "0\n");
}

// The ALL-BORROW spelling (the issue's second repro).
//
// RED on the base for the same reason. GREEN with the fix.
BEZEL_TEST(call_bounded_local_collection_store_9535,
           all_borrow_store_of_a_call_bounded_callback_into_a_local_collection_spec_28_3_4) {
    expectClean(runAotChecked(kAllBorrowLocalCollectionStore), 0, "0\n");
}

// The ALIAS spelling — the same sink reached through §28.14's "bound to
// locals".
//
// RED on the base for the same reason. GREEN with the fix.
BEZEL_TEST(call_bounded_local_collection_store_9535,
           alias_store_of_a_call_bounded_callback_into_a_local_collection_spec_28_14) {
    expectClean(runAotChecked(kAliasLocalCollectionStore), 0, "0\n");
}

// The LITERAL spelling — the same sink reached through a collection
// literal.
//
// RED on the base for the same reason. GREEN with the fix.
BEZEL_TEST(call_bounded_local_collection_store_9535,
           literal_store_of_a_call_bounded_callback_into_a_local_collection_spec_28_11) {
    expectClean(runAotChecked(kLiteralLocalCollectionStore), 0, "0\n");
}
