// Regression tests for issue #10027 -- a `for` over an ABSTRACT GENERIC
// source `AbsG<T>: IEnumerable<T>` (whose `GetEnumerator` is ABSTRACT),
// overridden by a NON-generic subclass at `string` (`LeafS: AbsG<string>`) and
// iterated through the BASE-typed local `AbsG<string>`, printed integer
// garbage instead of the strings.
//
// WHAT THE DOCUMENTS REQUIRE. spec §12.1 (v0.361): a call to a `virtual` /
// `abstract` member runs the runtime class's `override`; spec §14.1: `T` is
// bound throughout the instantiation (`AbsG<string>` binds `T := string`);
// spec §29.2 + stdlib §5: the loop variable is the `IEnumerable`'s element `E`
// (here `string`), and the loop drives the enumerator `GetEnumerator()`
// returned.
//
// THE DEFECT. `lowerIEnumerableFor` read the source's `GetEnumerator` return
// type OFF THE ABSTRACT BASE'S DECLARATION -- `owned IEnumerator<T>` -- so the
// element type it derived was the class's OPEN parameter, lowered to the `i32`
// PLACEHOLDER (the very erasure #9838's own note names). Three consequences:
//   * the loop variable's slot was an `i32`, so the body read the string
//     pointer's low 32 bits (MEASURED `1936879984`);
//   * the candidate set (`possibleEnumeratorClasses`) was admitted against the
//     same placeholder, so an `IEnumerator<int>` class in the same module was
//     taken as this source's enumerator class -- the wrong class driven over
//     the string loop -- and, with the checked set, the object matched no arm
//     and hit the #9908 trap (rc 134);
//   * the "the enumerator's `Current` gave nothing" fallback could not be
//     told from "the element IS a reference type" (both are `ptrTy()`), so it
//     overwrote a correct `string` element type with the placeholder.
//
// #9897's fix (eb7e658b8 / 8ab3a0bcd) does not cover this: its repro declares
// `GetEnumerator(): owned IEnumerator<int>` -- a CONCRETE element type -- so
// the declaration it reads is already the element type.
//
// THE FIX. The element type is read at the SOURCE's own instantiation
// (§14.1): the source's bindings are applied to the declared `IEnumerator<E>`
// argument, so `AbsG<string>` names `string` where the declaration named the
// open parameter `T`. Every read of that argument in the lowering (the
// candidate-set admission type, the checked set's element type, the roots'
// element types and the loop variable's element type) then uses that one
// answer, and the "the enumerator's `Current` gave nothing" fallback has
// nothing to overwrite: a `string` element lowers to `ptrTy()`, which the
// fallback's own `ga != ptrTy()` guard declines to replace.
//
// Every row below is RED on the base (r30-c1 @ cca886528) and GREEN after;
// the base output is quoted on each row.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const bezel::test::JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const bezel::test::JitResult& r, int exitCode,
                 const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// The issue's own repro, verbatim: the `for` over the BASE-typed local
// `AbsG<string>` prints the two strings, the 200x `IEnumerable<string>` view
// of the same object totals 400, and the program exits 0.
//
// Base: `1936879984` / `1936879984` / `400` -- the loop variable's slot was
// the `i32` placeholder and the body read the string pointer's low 32 bits.
BEZEL_TEST(for_in_generic_abstract_base_override_10027, issue_repro) {
    const std::string p =
        "module P;\n"
        "import System;\n"
        "public class EnS: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool _i := _i + 1; return _i <= 2; end MoveNext;\n"
        "  public property Current: string => (if _i = 1 then \"x\" else \"y\");\n"
        "end EnS;\n"
        "public abstract class AbsG<T>: IEnumerable<T>\n"
        "  public abstract method GetEnumerator(): owned IEnumerator<T>;\n"
        "end AbsG;\n"
        "public class LeafS: AbsG<string>\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<string> return new EnS(); end GetEnumerator;\n"
        "end LeafS;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: AbsG<string> := new LeafS();\n"
        "    for var x in b do Console.WriteLine(x); end for;\n"
        "    var d: IEnumerable<string> := b;\n"
        "    var n := 0;\n"
        "    for var r in 0..<200 do for var x in d do n := n + x.Length; end for; end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "x\ny\n400\n");
}

// The same defect, looped 200x over the BASE-typed local (the path that was
// wrong), under the ASan/LSan net: the loop drives the override's enumerator
// 200 times and no allocation leaks. Base: `1936879984` -- the same garbage,
// read out of the `i32` slot.
BEZEL_TEST(for_in_generic_abstract_base_override_10027,
           issue_repro_200x_base_typed_local_no_leak) {
    const std::string p =
        "module P;\n"
        "import System;\n"
        "public class EnS: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool _i := _i + 1; return _i <= 2; end MoveNext;\n"
        "  public property Current: string => (if _i = 1 then \"x\" else \"y\");\n"
        "end EnS;\n"
        "public abstract class AbsG<T>: IEnumerable<T>\n"
        "  public abstract method GetEnumerator(): owned IEnumerator<T>;\n"
        "end AbsG;\n"
        "public class LeafS: AbsG<string>\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<string> return new EnS(); end GetEnumerator;\n"
        "end LeafS;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: AbsG<string> := new LeafS();\n"
        "    var n := 0;\n"
        "    for var r in 0..<200 do for var x in b do n := n + x.Length; end for; end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(p);
    didNotCrash(r, 0, "400\n");
    assertNoLeak(r);
}

// The module ALSO holds an `IEnumerator<int>` class (`EnB`) and an `int`
// leaf. On the base the erased element type admitted `EnB` as this source's
// enumerator class, so the string loop was driven through the INT class
// (silently wrong: `10` / `20`), and with the checked set the object matched
// no arm and hit the #9908 trap (rc 134, "enumerator object of a class this
// IEnumerable<T> view or for-in was not compiled to drive").
//
// Base: rc 134 with that assertion; the fix prints the two strings.
BEZEL_TEST(for_in_generic_abstract_base_override_10027,
           int_enumerator_class_in_the_same_module) {
    const std::string p =
        "module P;\n"
        "import System;\n"
        "public class EnS: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool _i := _i + 1; return _i <= 2; end MoveNext;\n"
        "  public property Current: string => (if _i = 1 then \"x\" else \"y\");\n"
        "end EnS;\n"
        "public class EnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool _i := _i + 1; return _i <= 2; end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "end EnB;\n"
        "public abstract class AbsG<T>: IEnumerable<T>\n"
        "  public abstract method GetEnumerator(): owned IEnumerator<T>;\n"
        "end AbsG;\n"
        "public class LeafS: AbsG<string>\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<string> return new EnS(); end GetEnumerator;\n"
        "end LeafS;\n"
        "public class LeafI: AbsG<int>\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int> return new EnB(); end GetEnumerator;\n"
        "end LeafI;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: AbsG<string> := new LeafS();\n"
        "    for var x in b do Console.WriteLine(x); end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "x\ny\n");
}
