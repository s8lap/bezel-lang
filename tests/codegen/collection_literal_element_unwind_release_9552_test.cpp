// Regression tests for issue #9552 — a COLLECTION LITERAL whose LATER element
// throws leaked the element it had ALREADY stored (§28.3.11 *Exception-path
// discharge*, §28.9, §28.11, §15.4, v0.360).
//
// THE DEFECT.
//
// §28.11 (v0.360) "Collection element ownership" puts a FUNCTION type (and
// `string`) in the *runtime-managed reference* row, whose borrowing-family
// column reads "shared references": the store "stores the reference" — the
// collection holds a reference of its OWN on the element it stores — and the
// operations table gives that reference back when the slot goes away. §28.9
// (v0.360) puts the function value's heap-allocated closure cell under the
// runtime's lifetime, discharged EXACTLY ONCE by the holder of the reference.
//
// A collection literal builds its array element by element, and each element's
// reference is TAKEN as the element is stored (`litIsStrArr` →
// `emitStringRetain`; `litIsFnArr` → `emitFunctionElementSlotRetain`). So an
// element that is evaluated BEFORE the throwing one is already owned by the
// PARTIALLY BUILT literal. §28.3.11 (v0.360) then requires the exception edge
// to dispose it:
//
//   "When the full expression is instead exited by an exception … every
//    already-produced, not-yet-consumed unbound owned temporary is disposed
//    during unwinding by the same implicit try/finally mechanism as named
//    locals"
//
// The literal's exception-edge cleanup (`clit.elem.cleanup`) frees the
// partially built array with a per-element disposer — and that disposer was
// `elementDisposerArg`, which answers §28.11's CLASS row only
// (`elementPolicyFor` yields a `disposerThunk` for ClassOwned and NULL for
// every other row). For the runtime-managed row it was therefore NULL: the
// array's free skipped every element the literal had already taken a
// reference on, and each one leaked.
//
// MEASURED on the base (r30-c1 @ d24a87262), `bezelc --sanitize=address`
// (LeakSanitizer at exit), 200 iterations inside the program:
//
//   `Array<(int) -> int> := [P, Boom()]`  -> "SUMMARY: AddressSanitizer:
//     12800 byte(s) leaked in 200 allocation(s)."  (one 64 B closure cell per
//     throw)
//   `Array<(int) -> int> := [P, Boom(), G]` -> 12800 B / 200 (the MIDDLE
//     element throws: the FIRST is already stored)
//   `var g := lambda(...); [g, Boom()]`    -> 12800 B / 200 (the element is a
//     BORROW: the slot takes a reference of its OWN on top of the local's)
//   `var s := $"ov-{i}"; Array<string> := [s, Boom()]` -> 7690 B / 400 (the
//     `string` half of the same row)
//
// The program's own OUTPUT was correct throughout (every iteration's exception
// was caught and counted); only the elements' lifetimes were wrong.
//
// THE FIX. Two changes, both in the literal's exception edge (the
// `clit.elem.cleanup` block of `materializeHeapCollectionLiteral`):
//
//   1. THE PER-ELEMENT GIVE-BACK. The cleanup freed the partially built array
//      with a per-element disposer — and that disposer was
//      `elementDisposerArg`, which answers §28.11's CLASS row only
//      (`elementPolicyFor` yields a `disposerThunk` for ClassOwned and NULL
//      for every other row). For the runtime-managed row it was therefore
//      NULL: the array's free skipped every element the literal had already
//      taken a reference on, and each one leaked. It is now the SCOPE-END's
//      own give-back for the same literal: `bz$fnElemRelease` for a function
//      element, `bz$strElemRelease` for a string element, and the class row's
//      disposer unchanged. The gates are the literal's OWN insert-path gates
//      (`litIsStrArr` / `litIsFnArr`), so the TAKE and the GIVE-BACK read one
//      predicate and cannot drift apart.
//
//   2. THE UNWIND SCOPE. The cleanup block is a NESTED unwind handler, not a
//      scope-establishment point, so it must not narrow `unwindScopeDepth_`.
//      It used to, which emptied the pending check's disposal range and so
//      stopped the ENCLOSING scope's locals from being discharged when the
//      literal's element threw — the borrowed-element spellings below. That
//      broke the try/catch lowering's own invariant ("by then the body scope
//      has already been unwind-disposed AT THE THROW SITE", #2892). The other
//      nested-handler sites (the `new` argument cleanup, the #9516 closure-cell
//      arming) install `unwindTarget_` and leave `unwindScopeDepth_` alone.
//
// EXACTLY ONCE. The partially built array is freed by the cleanup and is
// NEVER returned to the caller, so the caller's scope-end free never sees it;
// an element that was NOT yet stored (the one whose evaluation threw) is not
// in the array and is not released by it; and the reference the insert path
// took is the very reference the give-back returns.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing (lane-contract §5 requires the checked oracle for disposal work).
// The rows LOOP (200 iterations inside the program), so the leak cannot hide
// under the sanitizer's noise.
//
// WHICH PART EACH ROW NEEDS. Rows 1 and 2 (the issue's repro and the
// middle-element shape) are RED on the base and need part 1. Rows 3 and 4
// (the BORROWED element spellings) are RED on the base and need BOTH parts —
// the collection's own reference on the element is given back by part 1, and
// the enclosing scope's own reference on it by part 2. Row 5 is the suite's
// boundary control (green on the base; red under the wrong fix named below).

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
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// THE ISSUE'S REPRO, VERBATIM: a collection literal whose LATER element
// throws, with the earlier element's closure cell already stored.
//
// RED on the base: "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200
// allocation(s)." GREEN with the fix: prints 200, exits 0, leaks nothing.
const char* kIssueRepro =
    "module M;\n"
    "public class Program\n"
    "  static method P(i: int): int => i;\n"
    "  static method Boom(): (int) -> int\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n"
    "  public static method Main(): int\n"
    "    var c := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      try\n"
    "        var l: Array<(int) -> int> := [P, Boom()];\n"
    "        c := c + l.Count;\n"
    "      catch\n"
    "        var e: Exception => do c := c + 1; end,\n"
    "      end try;\n"
    "    end for;\n"
    "    Console.WriteLine(c);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The MIDDLE element throws: the FIRST element is already stored and the
// THIRD is never evaluated — so the give-back must release the first and
// must NOT release the third (which was never stored).
//
// RED on the base for the same reason (12800 B / 200 allocations). GREEN with
// the fix.
const char* kMiddleElementThrows =
    "module M;\n"
    "public class Program\n"
    "  static method P(i: int): int => i;\n"
    "  static method G(i: int): int => i * 2;\n"
    "  static method Boom(): (int) -> int\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n"
    "  public static method Main(): int\n"
    "    var c := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      try\n"
    "        var l: Array<(int) -> int> := [P, Boom(), G];\n"
    "        c := c + l.Count;\n"
    "      catch\n"
    "        var e: Exception => do c := c + 1; end,\n"
    "      end try;\n"
    "    end for;\n"
    "    Console.WriteLine(c);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The BORROWED element: the local `g` owns a reference on its cell and the
// literal's slot takes a reference of the COLLECTION'S OWN on top of it, so
// the give-back must return exactly the collection's reference — the local's
// own reference is discharged by the local's own unwind.
//
// RED on the base (12800 B / 200 allocations). GREEN with the fix.
const char* kBorrowedElement =
    "module M;\n"
    "public class Program\n"
    "  static method Boom(): (int) -> int\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n"
    "  public static method Main(): int\n"
    "    var c := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      try\n"
    "        var g := lambda(x: int) => x * 7;\n"
    "        var l: Array<(int) -> int> := [g, Boom()];\n"
    "        c := c + l.Count;\n"
    "      catch\n"
    "        var e: Exception => do c := c + 1; end,\n"
    "      end try;\n"
    "    end for;\n"
    "    Console.WriteLine(c);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The STRING half of the same §28.11 row: a runtime-built string element
// (a CONSTANT string is immortal and would hide the leak).
//
// RED on the base (7690 B / 400 allocations). GREEN with the fix.
const char* kStringElement =
    "module M;\n"
    "public class Program\n"
    "  static method Boom(): string\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n"
    "  public static method Main(): int\n"
    "    var c := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      try\n"
    "        var s := $\"ov-{i}\";\n"
    "        var l: Array<string> := [s, Boom()];\n"
    "        c := c + l.Count;\n"
    "      catch\n"
    "        var e: Exception => do c := c + 1; end,\n"
    "      end try;\n"
    "    end for;\n"
    "    Console.WriteLine(c);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE OWNING TWIN — the suite's boundary control.
//
// `OwningArray<R>` is an OWNING-family collection: its element slot is
// §28.11's CLASS row (ClassOwned), so the throw-edge cleanup already passed
// the class disposer and the element was disposed exactly once BEFORE this
// fix. It is GREEN on the base and GREEN with the fix — and it is RED under a
// plausible wrong fix: one that installs the runtime-managed give-back for
// the owning family too (`bz_closure_release` on a CLASS element reads the
// class's vtable word as a refcount and corrupts it), or one that lets BOTH
// the throw-edge cleanup and the scope-end free dispose the same element.
//
// MEASURED on the base: 0 leaked bytes / 0 leaked allocations.
const char* kOwningTwin =
    "module M;\n"
    "public class R\n"
    "  public V: int := 0;\n"
    "end R;\n"
    "public class Program\n"
    "  static method Boom(): owned R\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n"
    "  public static method Main(): int\n"
    "    var c := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      try\n"
    "        var l: OwningArray<R> := [new R(), Boom()];\n"
    "        c := c + l.Count;\n"
    "      catch\n"
    "        var e: Exception => do c := c + 1; end,\n"
    "      end try;\n"
    "    end for;\n"
    "    Console.WriteLine(c);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// THE REGRESSION ROW: the issue's repro, verbatim, in a 200x loop.
//
// RED on r30-c1 @ d24a87262: "SUMMARY: AddressSanitizer: 12800 byte(s) leaked
// in 200 allocation(s)." GREEN with the fix: prints 200, exits 0, leaks
// nothing.
BEZEL_TEST(collection_literal_element_unwind_release_9552,
           issue_repro_array_literal_element_is_released_spec_28_3_11) {
    expectClean(runAotChecked(kIssueRepro), 0, "200\n");
}

// The MIDDLE element throws: the first element is already stored.
//
// RED on the base for the same reason. GREEN with the fix.
BEZEL_TEST(collection_literal_element_unwind_release_9552,
           middle_element_throw_releases_the_stored_element_spec_28_3_11) {
    expectClean(runAotChecked(kMiddleElementThrows), 0, "200\n");
}

// The BORROWED element: the collection's own reference on the cell is
// returned, the local's reference is not.
//
// RED on the base for the same reason. GREEN with the fix.
BEZEL_TEST(collection_literal_element_unwind_release_9552,
           borrowed_closure_element_is_released_spec_28_11) {
    expectClean(runAotChecked(kBorrowedElement), 0, "200\n");
}

// The STRING half of the same §28.11 row.
//
// RED on the base (7690 B / 400 allocations). GREEN with the fix.
BEZEL_TEST(collection_literal_element_unwind_release_9552,
           string_element_is_released_spec_28_11) {
    expectClean(runAotChecked(kStringElement), 0, "200\n");
}

// THE OWNING TWIN — the suite's boundary control (green on the base; RED
// under the double-dispose wrong fix named in the comment above).
BEZEL_TEST(collection_literal_element_unwind_release_9552,
           owning_twin_disposes_its_element_exactly_once_spec_28_11) {
    expectClean(runAotChecked(kOwningTwin), 0, "200\n");
}
