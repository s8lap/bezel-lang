// Regression tests for issue #10491 -- a stdlib §5 LINQ TERMINAL called on an
// EXTENSION body's `this` DISPOSED the extension's receiver, so the caller's
// own scope-end auto-drop read the freed wrapper: a heap-use-after-free.
//
// WHAT THE DOCUMENTS REQUIRE (spec §26.7 *Ownership in extensions*, v0.363;
// §28.3 *Producers* K3, §28.9, v0.363; stdlib §5, v0.363):
//   §26.7: "The receiver is always a borrow; extensions cannot store `this`,
//   return it as `owned`, or dispose it."
//   §28.3 K3: a terminal's source disposal must not discharge a borrow the
//   callee does not own.
//   §28.3: the CALLER's scope-end auto-drop is the owner's single disposal
//   point for the value it owns.
//
// THE DEFECT. `materializeVtableIEnumerableToArray` (src/codegen/
// LlvmBackend_Calls3.cpp) decides whether the §5 terminal's SOURCE is the
// terminal's to dispose with `materializeSourceIsNamed`: "is the receiver a
// NAMED source, one owned by a scope or an object rather than by this
// expression?". A local, a parameter, a field, a lend property and a member
// access all answer YES; the RECEIVER (`this`) answered NO, because `this`
// carries no symbol and the old test had no arm for it. The drain then
// called the receiver's vtable slot 1 (Dispose) on `this` -- the extension
// disposing its receiver, which §26.7 forbids -- and the CALLER's scope-end
// auto-drop read the freed wrapper.
//
// MEASURED on r30-c1 (the base of this fix), `bezelc --sanitize=address`:
//   "heap-use-after-free on address 0x...040 ... READ of size 8 ... in main",
//   "0x...040 is located 0 bytes inside of 32-byte region",
//   "freed by thread T0 here: ... in bz$arrenum$i32$Dispose",
//   "previously allocated by thread T0 here: ... in main".
// The 32-byte region is the `IEnumerable<int>` wrapper the
// `var e: IEnumerable<int> := a;` local holds.
//
// ORACLE. `runAotChecked` -- the checked AOT path with the AddressSanitizer
// pass over the GENERATED code and LeakSanitizer at exit. Every row asserts
// the program's own output AND its exit code AND that neither sanitizer
// fired, so a silent zero-fill cannot pass. The rows LOOP (200 iterations
// inside the program), so a per-call leak cannot hide under the sanitizer's
// noise.
//
// ROWS 1-3 are RED on the base and GREEN with the fix. Row 4 is the BOUNDARY
// CONTROL (green on the base by design): it is red under the plausible WRONG
// fix for #10491 -- "widen the vtable drain's source rule to the user drain's
// ownership classification (`isFreshOwnedClassProducer`), so that every
// source that is not a fresh owned CLASS producer is treated as a borrow" --
// because that rule answers FALSE for an interface-typed `owned
// IEnumerable<int>` result and the owned source then LEAKS.
//
// The USER-class drain (`materializeUserEnumerableToArray`) already asked the
// OWNERSHIP question (`isFreshOwnedClassProducer`: "a variable / field /
// `this` / property receiver is ... never a fresh producer") and so already
// left the receiver alone; the vtable-backed drain had a weaker, syntactic
// rule and did not. The fix gives the vtable-backed drain the same answer.
//
// per §26.7, §28.3 K3, §28.9 (issue #10491)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated -- the sanitizer report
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

// The extension block, as the issue spells it: a USER `extension
// IEnumerable<T>` whose body is a §5 TERMINAL over the body's own `this`.
// `head` is the extension's head ("IEnumerable<T>" or "IEnumerable<int>"),
// `body` the member's body ("=> this.Count();" or the block form).
std::string extProgram(const std::string& head, const std::string& body) {
    return "module Conf;\n"
           "extension " + head + "\n"
           "  public method TagC(): int " + body + "\n"
           "end;\n"
           "public class Program\n"
           "  public static method Main()\n"
           "    var total := 0;\n"
           "    for var i in 0..<200 do\n"
           "      var a: Array<int> := [1, 2, 3];\n"
           "      var e: IEnumerable<int> := a;\n"
           "      total := total + e.TagC();\n"
           "    end for;\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

// The fresh-temporary control: the terminal over a source NOBODY else owns.
// The terminal disposes it (that is the terminal's own §28.3 obligation), so
// the owned source is freed exactly once -- no leak under the checked oracle.
std::string tmpProgram() {
    return "module Conf;\n"
           "public class TEnum: IEnumerator<int>\n"
           "  private _i: int := 0;\n"
           "  public constructor() end constructor;\n"
           "  public method MoveNext(): bool\n"
           "    _i := _i + 1;\n"
           "    return _i <= 3;\n"
           "  end MoveNext;\n"
           "  public property Current: int => _i;\n"
           "end TEnum;\n"
           "public class TSource: IEnumerable<int>\n"
           "  public constructor() end constructor;\n"
           "  public method GetEnumerator(): owned IEnumerator<int>\n"
           "    return new TEnum();\n"
           "  end GetEnumerator;\n"
           "end TSource;\n"
           "public class Program\n"
           "  public static method Main()\n"
           "    var total := 0;\n"
           "    for var i in 0..<200 do\n"
           "      total := total + Make()!.Count();\n"
           "    end for;\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "  public static method Make(): owned IEnumerable<int>?\n"
           "    return new TSource();\n"
           "  end Make;\n"
           "end Program;\n";
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const std::string& program, const std::string& out) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's own repro shape: a generic `extension IEnumerable<T>` whose
// member is an EXPRESSION-bodied §5 terminal over `this`. RED on the base:
// the drain disposed the receiver and the caller's auto-drop read it freed.
BEZEL_TEST(materialize_ext_this_receiver_10491,
           generic_extension_expression_body_does_not_dispose_the_receiver) {
    expectClean(extProgram("IEnumerable<T>", "=> this.Count();"), "600\n");
}

// The same shape with a NON-generic head (`extension IEnumerable<int>`): the
// receiver is still a borrow, so the terminal must still leave it alone.
BEZEL_TEST(materialize_ext_this_receiver_10491,
           nongeneric_extension_expression_body_does_not_dispose_the_receiver) {
    expectClean(extProgram("IEnumerable<int>", "=> this.Count();"), "600\n");
}

// The same shape with a BLOCK body (`return this.Count();`): the terminal is
// the same call, so the receiver is still the caller's to dispose.
BEZEL_TEST(materialize_ext_this_receiver_10491,
           generic_extension_block_body_does_not_dispose_the_receiver) {
    expectClean(extProgram("IEnumerable<T>", "\n    return this.Count();\n  end TagC;"),
                "600\n");
}

// BOUNDARY CONTROL (base-green by design; red under the wrong fix the commit
// body names). The terminal over a FRESH TEMPORARY still disposes it: the
// temporary has no other owner, so the terminal's discharge is the only one.
BEZEL_TEST(materialize_ext_this_receiver_10491,
           fresh_temporary_source_is_still_disposed_by_the_terminal) {
    expectClean(tmpProgram(), "600\n");
}
