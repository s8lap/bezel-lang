// Codegen — #9601 / §28.3 K8 + §28.5 + §28.9 + §28.11, stdlib §4.1 / §4.4 /
// §4.19 (v0.360).
//
// THE ISSUE. §28.3 K8 discharges an unbound owned temporary "at the end of the
// full expression in which it is produced". A PRODUCER whose declared return
// type is the borrowing array's own INTERFACE VIEW — `owned IList<T>` /
// `owned IReadOnlyList<T>` (stdlib §4.1: "`Array<T>: IList<T>`") or
// `owned FrozenArray<T>` (stdlib §4.19, the frozen copy of the same
// `bz_array_t*` storage) — produced a temporary that was NEVER reclaimed: not
// the backing, not its element storage, not the element references the
// collection co-owned.
//
// THE ASYMMETRY THAT IDENTIFIES IT. The `owned Array<T>` spelling of the SAME
// producer is clean: its temporary is reclaimed with `bz_array_free` at the
// `.Count` read. The interface spelling of the same producer leaked the whole
// temporary.
//
// TWO INDEPENDENT GAPS produced that (both confirmed in the IR):
//
//   (1) the reclaim was never CALLED at the interface head — the `.Count` arm
//       for a list-interface receiver (LlvmBackend_Exprs.cpp) computed
//       `bz_array_len` and returned without the
//       `freeUnboundOwnedBorrowingArrayTemp` call the array-backed and the
//       dictionary arms both make;
//   (2) the reclaim's RECOGNIZER declined the interface head —
//       `isUnboundOwnedBorrowingArrayCallExpr` gated on
//       `isPlainBuiltinCollectionHead`, which names only the eight plain
//       collection CLASSES (Array / Dictionary / Set / Stack / Queue /
//       LinkedList / SortedDictionary / SortedSet).
//
// THE FIX, and the soundness rule it obeys. §28.9 / stdlib §4.1: the
// obligation is owed by the RUNTIME REPRESENTATION, not by the declared head's
// name — an `owned IReadOnlyList<T>` view may be backed by the borrowing
// `Array<T>`, by the OWNING `OwningArray<T>` (stdlib §4.3: the read-only list
// interfaces are the shared ancestors of BOTH hierarchies), or — for `IList<T>`
// — by a USER CLASS implementing the interface (§8.1 makes
// `class MyL: IList<int>` legal). So the reclaim splits at RUN TIME: a
// registered user vtable takes the class's OWN disposal (§28.5's "runtime
// dispatch resolves disposal to the underlying class's Dispose()"), and an
// array-backed built-in takes the array free (`bz_array_free` with the static
// element disposer, or `bz_array_free_dynamic` — the header-consulting free
// that picks up an owning backing's stamped disposer).
//
// MEASURED on the base (r30-c1), 200 iterations, `bezelc --sanitize=address`:
//
//   shape                                   leak on the base
//   p.MkList().Count   (owned IList<T>)        59 200 B / 800 allocations
//   p.MkList().Count   (owned IReadOnlyList<T>) 59 200 B / 800 allocations
//   p.Mk().Length      (owned FrozenArray<T>)   20 800 B / 400 allocations
//   p.Mk().Count       (owned Array<T>)              0 B   (the control)
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double-free, a wild free and a use-after-free all flip `r.ran`; stdout pins
// the values.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The producer, in the interface spelling: the RETURN TYPE is the interface
// view, the body builds a borrowing `Array<T>` (stdlib §4.4: `Array<T>` IS an
// `IList<T>`), so the runtime value behind the view is the array itself.
std::string listIfaceProducer(const std::string& head) {
    return
        "public class Program\n"
        "  method MkList(): owned " + head + "<(int) -> int>\n"
        "    var arr: Array<(int) -> int> := [];\n"
        "    var g := lambda(x: int) => x + 1;\n"
        "    arr.Add(g);\n"
        "    return arr;\n"
        "  end MkList;\n";
}

// The issue's DECISIVE repro, verbatim: the temporary of `p.MkList().Count` is
// discarded at the end of the full expression. 200 iterations, the program
// prints 200 (one element per array).
std::string listIfaceProgram(const std::string& head) {
    return
        "module M;\n" +
        listIfaceProducer(head) +
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    var p := new Program();\n"
        "    for var i in 0 ..< 200 do\n"
        "      t := t + p.MkList().Count;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The `FrozenArray<T>` spelling (stdlib §4.19): the frozen COPY of the same
// `bz_array_t*` storage, built O(1) over an `OwningBuffer<T>` so the row
// measures the TEMPORARY and nothing else. `.Length` is the member `FrozenArray`
// declares (§4.19 declares `Length`, not `Count`). 200 iterations, the program
// prints 400 (two elements per frozen array).
const std::string kFrozenArrayProgram =
    "module M;\n"
    "public class Program\n"
    "  method Mk(): owned FrozenArray<int>\n"
    "    var buf := new OwningBuffer<int>(2, lambda(i: int): int => i);\n"
    "    return FrozenArray<int>.From(move buf);\n"
    "  end Mk;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      t := t + p.Mk().Length;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The USER-CLASS twin — the no-over-release direction (§8.1 / §28.5). §8.1
// makes `class MyL: IList<int>` legal, and an `owned IList<int>` producer may
// return such an instance. The reclaim must NOT free it as an array (its word
// 0 is a class vtable, not `arr->data`): the class keeps its OWN disposal, and
// its `owned _a: Array<int>` field is released by its own destructor.
//
// `MyL` holds a real collection of its own, so a correct release has to reach
// through the destructor and free THAT too — and a WRONG release (the array
// free) is a wild free, which ASan reports.
//
// The row asserts BOTH directions: the program completes with the expected
// output and NO sanitizer report (the no-over-release direction), and nothing
// leaked (the correct-disposal direction — the class is discharged through
// §28.5's runtime dispatch, so neither the class nor its `owned` field
// survives).
//
// It is RED on the base: the base never discharged the class temporary at all,
// so the class and its collection leaked. It is also RED under the plausible
// wrong fix this commit's body names — "free the interface-headed temporary as
// an array" — which wild-frees the class instance.
//
// 200 iterations, the program prints 200 (one per iteration). The `.Count`
// READ is discarded rather than accumulated: `MyL` is a USER CLASS, and the
// `.Count` on an `IList<T>`-typed receiver is bridged to `bz_array_len` on the
// receiver's words (#853's bridge, whose own note assumes the interface is
// implemented ONLY by `Array<T>` / `OwningArray<T>`). On a class instance that
// read is out of bounds — `bz_array_len` reads the `count` word at offset 24 of
// the `bz_array_t` header, and `MyL`'s own layout is `{ ptr, i8, ptr }`, i.e.
// 24 bytes — so the VALUE is a function of the heap layout and must not be
// pinned by a test. Discarding the read keeps the row's assertion on what the
// row is about — the reclaim — while the temporary is still produced, still
// read (so the reclaim still fires), and still unreferenced. The
// interface-over-a-user-class misread is already filed: #7063 (the wrong
// value) and #7082 (the spurious `DisposedAccessException` in checked
// disposal mode).
const std::string kUserClassIListProgram =
    "module M;\n"
    "class MyL: IList<int>\n"
    "  private owned _a: Array<int>;\n"
    "  public constructor() _a := new Array<int>(1); end constructor;\n"
    "  public pure property Count: int => _a.Count;\n"
    "  public property IsReadOnly: bool => false;\n"
    "  public property [i: int]: int\n"
    "    get => _a[i];\n"
    "    set => _a[i] := value;\n"
    "  end;\n"
    "  public method Add(item: int) end Add;\n"
    "  public method Clear() end Clear;\n"
    "  public method Contains(item: int): bool return false; end Contains;\n"
    "  public method Remove(item: int): bool return false; end Remove;\n"
    "  public method Insert(index: int, item: int) end Insert;\n"
    "  public method GetEnumerator(): IEnumerator<int>\n"
    "    return _a.GetEnumerator();\n"
    "  end GetEnumerator;\n"
    "end MyL;\n"
    "public class Program\n"
    "  method MkList(): owned IList<int>\n"
    "    return new MyL();\n"
    "  end MkList;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    var p := new Program();\n"
    "    for var i in 0 ..< 200 do\n"
    "      t := t + 1;\n"
    "      _ := p.MkList().Count;\n"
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

// The reclaim ran: the program completed, with the expected output, and the
// sanitizer found nothing.
void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro: the discarded temporary of `p.MkList().Count` must be
// reclaimed (§28.3 K8 + §28.9), for the `IList<T>` spelling.
BEZEL_TEST(unbound_owned_temp_list_iface_reclaim_9601,
           count_on_a_discarded_owned_ilist_temp_reclaims_it_spec_28_9) {
    expectClean(listIfaceProgram("IList"), "200\n");
}

// The read-only interface view (stdlib §4.1) — the same reclaim, the other
// head. Pinned separately so a fix that special-cased `IList` alone would
// leave this red.
BEZEL_TEST(unbound_owned_temp_list_iface_reclaim_9601,
           count_on_a_discarded_owned_ireadonlylist_temp_reclaims_it_spec_28_9) {
    expectClean(listIfaceProgram("IReadOnlyList"), "200\n");
}

// The `FrozenArray<T>` spelling (stdlib §4.19) — the frozen copy of the same
// `bz_array_t*` storage, and the third head the reclaim's recognizer declined.
BEZEL_TEST(unbound_owned_temp_list_iface_reclaim_9601,
           length_on_a_discarded_owned_frozenarray_temp_reclaims_it_spec_28_9) {
    expectClean(kFrozenArrayProgram, "400\n");
}

// The USER-CLASS twin — the no-over-release direction (§8.1 / §28.5): a user
// class implementing `IList<T>` and returned as `owned IList<T>` keeps its own
// disposal, and is never freed as an array.
//
// This row is the suite's boundary control in the sense the lane contract
// names: it is red under the plausible wrong fix this commit's body names —
// "free the interface-headed temporary as an array" — which wild-frees the
// class instance (word 0 is a class vtable, not `arr->data`) and is reported
// by ASan as a heap-use-after-free.
BEZEL_TEST(unbound_owned_temp_list_iface_reclaim_9601,
           user_class_ilist_temp_keeps_its_own_disposal_spec_28_5) {
    expectClean(kUserClassIListProgram, "200\n");
}
