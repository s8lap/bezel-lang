// Regression tests for issue #9617 — `for var g in p.MkList()` over an
// `IList<T>`-typed CALL source SEGV'd, and the interface-typed view of an
// owned collection producer leaked its source.
//
// THE DEFECT.
//
// §29.2's `for` desugaring has two protocols for the builtin iteration-
// interface family: the ITERATOR-FORMAT protocol (the source is an
// enumerator frame; `GetEnumerator` is vtable slot 4) and the ARRAY-BACKED
// protocol (the source is a `bz_array_t*`; `bz_array_len` +
// `bz_array_ptr_at`). Which one applies is decided by
// `Emitter::classifyBuiltinForInSource` — and its `CallExpr` arm decided it
// from the SOURCE EXPRESSION'S SHAPE, not from the source's type:
//
//     // Heuristic: if the iterable is a CallExpr → assume iterator
//     // (vtable-backed). If it's an identifier (parameter/local) → assume
//     // array-backed (bz_array_t*).
//
// An `IList<T>`-typed source is in the builtin iteration-interface family
// (`IList<T>` / `IReadOnlyList<T>` / `ICollection<T>` /
// `IReadOnlyCollection<T>`, stdlib §4.1) but its value is a VIEW of a
// backing collection — a `bz_array_t*` (stdlib §4.4: "`Array<T>: IList<T>`")
// — NOT an enumerator frame. The vtable protocol read word 1 of the value as
// the interface map and called its slot 4 (`GetEnumerator`), but word 1 of a
// `bz_array_t` header is the per-instantiation type descriptor, so the
// generated code called a wild pointer.
//
// MEASURED on the base (r30-c1 @ 4ea592799), `bezelc --sanitize=address`
// (200 iterations inside the program):
//
//   `for var g in p.MkList()`  (owned IList<(int) -> int>)
//     -> "ERROR: AddressSanitizer: SEGV on unknown address 0x000000000010"
//        (a READ access)
//   `for var s in p.MkList()`  (owned IList<string>)
//     -> "SEGV ... in bz_array_desc"
//
// The BOUND twin of the same producer (`var xs := p.MkList(); for var g in
// xs do`) ran to completion and printed 400 — the two spellings differ only
// in the source's SHAPE, which is the inconsistency the named-source arms of
// the classifier had already resolved (a named source of a richer head keeps
// the array-backed protocol).
//
// THE SECOND HALF — the leak. §29.11 gives the OBLIGATION to the loop for a
// source it owns: "a freshly produced source value with no owning binding ...
// is owned by this loop — dispose it once when the loop ends". The
// `owned Array<T>`-typed call twin has had that disposal since #1055 (the
// concrete path's `freeUnboundOwnedBorrowingArrayTemp` call); the
// interface-typed view of the very same producer had NONE — the array-backed
// branch of `lowerIEnumerableBuiltinFor` emitted no free of the source at
// all, so the producer's backing, its element storage and the element
// references the collection co-owned all leaked, once per iteration.
//
// THE FIX. Two changes, both in the for-in lowering:
//
//   1. the classifier's `CallExpr` arm decides the protocol from the SOURCE'S
//      HEAD — the same head the named-source arms read. The two
//      ITERATOR-FORMAT heads (`IEnumerable<T>` / `IOwningEnumerable<T>`)
//      keep the vtable protocol; the four RICHER heads take the array-backed
//      protocol, exactly as a NAMED source of the same type already did;
//   2. the array-backed branch disposes the source the loop owns — a fresh
//      `owned`-returning interface-typed CALL — exactly once at the loop's
//      end, through the RUNTIME-split release
//      (`Disposal::collIfaceRuntimeKind`: a registered user vtable takes the
//      class's own Dispose per §28.5, every other backing takes
//      `bz_runtime_dispose`'s kind dispatch), with the §28.11 per-element
//      discharge (the `string` / function element release thunks).
//
// ORACLE. `runAotChecked` — the checked AOT path with the
// AddressSanitizer/LSan pass over the GENERATED module. `runAot` CANNOT be
// the oracle for the leak half: it does not set `opts.sanitizeAddress`, so a
// leak would go unreported and the row would be green on the base — pinning
// nothing (tests/README.md, "runAot does NOT leak-check"). The rows LOOP
// (200 iterations inside the program), so the leak cannot hide under the
// sanitizer's noise.
//
// The third row is the suite's NAMED CONTROL: the `owned Array<T>`-typed
// spelling of the SAME producer — the twin the issue names ("the same loop
// over a BOUND local of the same type runs to completion"), the shape that
// was already correct before the fix. It is green on the base and green on
// the tip, which is what makes it a control: it shows the fix is specific to
// the interface-typed VIEW and leaves the concrete path alone. It is also
// red under the plausible wrong fix the commit body names — a fix that
// disposed the source of EVERY call source (not only an `owned`-returning
// one) would free the twin's storage while the loop still reads it.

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
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// ROW 1's program — the issue's LITERAL repro. The producer's declared return
// type is `owned IList<(int) -> int>`: the interface VIEW of the array
// (§28.9 / stdlib §4.4), and the element is a FUNCTION value, so the
// collection co-owns one reference per slot (§28.11) and the free must give
// it back.
//
// The body loops 200 times, so a per-iteration leak cannot hide under the
// sanitizer's noise. 200 iterations x one element x (1 + 1) = 400.
const char* kFnElementProgram = R"BZL(
module M;

public class Program
  method MkList(): owned IList<(int) -> int>
    var arr: Array<(int) -> int> := [];
    var g := lambda(x: int) => x + 1;
    arr.Add(g);
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      for var g in p.MkList() do
        t := t + g(1);
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

// ROW 2's program — the STRING-element twin: the same shape with a `string`
// element. §28.11's runtime-managed reference row: the collection co-owns
// one +1 per stored string, and the free releases it.
// 200 iterations x ("ab".Length + "cde".Length) = 200 x 5 = 1000.
const char* kStringElementProgram = R"BZL(
module M;

public class Program
  method MkList(): owned IList<string>
    var arr: Array<string> := [];
    arr.Add("ab");
    arr.Add("cde");
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      for var s in p.MkList() do
        t := t + s.Length;
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

// ROW 3's program — the suite's NAMED CONTROL: the `owned Array<string>`-
// typed spelling of the SAME producer — the concrete path, which was already
// correct before the fix (its source free is #1055's). Green on the base and
// green on the tip: the fix is specific to the interface-typed VIEW.
//
// It is red under the plausible wrong fix the commit body names — a fix that
// disposed the source of EVERY call source (not only an `owned`-returning
// one) would free this twin's storage while the loop still reads it.
const char* kArrayTypedControlProgram = R"BZL(
module M;

public class Program
  method MkList(): owned Array<string>
    var arr: Array<string> := [];
    arr.Add("ab");
    arr.Add("cde");
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      for var s in p.MkList() do
        t := t + s.Length;
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: `for var g in p.MkList()` over an
// `owned IList<(int) -> int>` producer.
//
// RED on the base: the program SEGVs (ASan: "SEGV on unknown address
// 0x000000000010", a READ access) before it can print anything. GREEN with
// the fix: 400.
// ===========================================================================
BEZEL_TEST(forin_ilist_call_source_9617,
           issue_repro_forin_ilist_call_source_is_iterated_spec_29_2) {
    expectClean(runAotChecked(kFnElementProgram), 0, "400\n");
}

// ===========================================================================
// ROW 2 — the STRING-element twin: the same shape with a `string` element.
//
// RED on the base: the program SEGVs (ASan: "SEGV ... in bz_array_desc").
// GREEN with the fix: 1000.
// ===========================================================================
BEZEL_TEST(forin_ilist_call_source_9617,
           forin_ilist_call_source_with_a_string_element_is_iterated_spec_29_2) {
    expectClean(runAotChecked(kStringElementProgram), 0, "1000\n");
}

// ===========================================================================
// ROW 3 — the suite's NAMED CONTROL: the `owned Array<string>`-typed spelling
// of the SAME producer. Green on the base and green on the tip.
// ===========================================================================
BEZEL_TEST(forin_ilist_call_source_9617,
           forin_array_typed_call_source_is_unaffected_spec_29_2) {
    expectClean(runAotChecked(kArrayTypedControlProgram), 0, "1000\n");
}
