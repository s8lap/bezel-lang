// Codegen — #9616 / §28.9 + §28.11, stdlib §4.1 / §4.4 (v0.360).
//
// THE ISSUE. A NAMED local bound from an `owned IList<(int) -> int>` /
// `owned IReadOnlyList<(int) -> int>` producer (the borrowing array's own
// INTERFACE VIEW, stdlib §4.4: "`Array<T>: IList<T>`") never gave back the
// function-typed element slot's co-owned reference at scope end: the closure
// cell (64 B) and its environment (8 B) leaked once per local. The
// `owned Array<(int) -> int>` twin of the SAME producer, element and loop was
// clean.
//
// WHY. §28.11's element-slot policy puts a function type in the SAME
// *runtime-managed reference* row as `string`: the collection co-owns ONE
// reference per slot (the TAKE half is the store) and the collection's own free
// gives it back. The pair is a property of the RUNTIME slot, not of the static
// spelling of the receiver (#9104: `isFunctionSlotPairedCollectionName` names
// `Array` / `IList` / `IReadOnlyList` / `FrozenArray`). The scope-end
// registration of a list-interface-typed local (`registerUsingDisposal`'s
// `listInterfaceTypeOfLocal` arm) derived the element policy and the `string`
// release thunk but NEVER the function-element thunk, so the view's free
// (`bz_array_free_dynamic`) stranded the slot's reference. The temporary twin
// is #9601; the `Array<Fn>` local is #9104.
//
// MEASURED on the base (r30-c1), 200 iterations, `bezelc --sanitize=address`:
//
//   shape                                          leak on the base
//   var a := p.MkList()   (owned IList<Fn>)        14 400 B / 400 allocations
//   var a := p.MkList()   (owned IReadOnlyList<Fn>) 14 400 B / 400 allocations
//   var a := p.MkList()   (owned Array<Fn>)              0 B  (the control)
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release, a wild free and a use-after-free all flip `r.ran`; stdout pins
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
// view; the body builds a borrowing `Array<(int) -> int>` whose slot co-owns a
// reference of the lambda's cell, so the runtime value behind the view is the
// array itself. `Pass` re-returns a named local (a local RETURNED).
std::string producer(const std::string& head) {
    return
        "module M;\n"
        "public class Program\n"
        "  method MkList(): owned " + head + "<(int) -> int>\n"
        "    var arr: Array<(int) -> int> := [];\n"
        "    var g := lambda(x: int) => x + 1;\n"
        "    arr.Add(g);\n"
        "    return arr;\n"
        "  end MkList;\n"
        "  method Pass(): owned " + head + "<(int) -> int>\n"
        "    var q := this.MkList();\n"
        "    return q;\n"
        "  end Pass;\n";
}

std::string program(const std::string& head, const std::string& body) {
    return producer(head) +
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    var p := new Program();\n"
        "    for var i in 0 ..< 200 do\n" +
        body +
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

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

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro verbatim: a NAMED local bound from an `owned IList<Fn>`
// producer gives its slot's reference back at scope end (§28.9, §28.11).
BEZEL_TEST(named_local_list_iface_function_element_release_9616,
           named_ilist_local_gives_back_function_element_spec_28_11) {
    expectClean(program("IList",
        "      var a := p.MkList();\n"
        "      t := t + a.Count;\n"), "200\n");
}

// The read-only interface view (stdlib §4.4) — the other head of the pair set.
// Pinned separately so a fix that special-cased `IList` alone stays red.
BEZEL_TEST(named_local_list_iface_function_element_release_9616,
           named_ireadonlylist_local_gives_back_function_element_spec_28_11) {
    expectClean(program("IReadOnlyList",
        "      var a := p.MkList();\n"
        "      t := t + a.Count;\n"), "200\n");
}

// `using var` (§28.10) takes the same scope-end free.
BEZEL_TEST(named_local_list_iface_function_element_release_9616,
           using_var_ilist_local_gives_back_function_element_spec_28_10) {
    expectClean(program("IList",
        "      using var a := p.MkList();\n"
        "      t := t + a.Count;\n"), "200\n");
}

// A local that reads its element: the slot's reference is LIVE until the free
// (a release that ran too early would be a use-after-free here), and the
// values pin the invocation: sum over i in 0..<200 of (i + 1) = 20100.
BEZEL_TEST(named_local_list_iface_function_element_release_9616,
           named_ilist_local_invoked_element_then_released_spec_28_11) {
    expectClean(program("IList",
        "      var a := p.MkList();\n"
        "      t := t + a[0](i);\n"), "20100\n");
}

// A local that is itself fed by a RETURNED local (`Pass` returns its named
// local `q`): `q` is moved out by the return (no second release), and the
// receiving local releases the slot exactly once.
BEZEL_TEST(named_local_list_iface_function_element_release_9616,
           named_ilist_local_from_returned_local_releases_once_spec_28_3) {
    expectClean(program("IList",
        "      var a := p.Pass();\n"
        "      t := t + a.Count;\n"), "200\n");
}

// A local passed on with `move`: the source's disposal is discharged by the
// move (null-store), the destination releases the slot exactly once — no
// double release, no leak.
BEZEL_TEST(named_local_list_iface_function_element_release_9616,
           named_ilist_local_moved_on_releases_once_spec_28_3) {
    expectClean(program("IList",
        "      var a := p.MkList();\n"
        "      var b := move a;\n"
        "      t := t + b.Count;\n"), "200\n");
}
