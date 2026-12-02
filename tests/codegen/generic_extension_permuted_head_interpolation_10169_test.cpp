// Codegen — issue #10169 (§26.4 *Type-parameter binding* / §18.5, v0.361):
// inside a PERMUTED generic extension block, an interpolation hole
// `$"{this.b}"` formatted the field at the NAME-bound type, not the
// POSITIONAL one.
//
// §26.4: the head's bare identifiers bind fresh block parameters, bound by
// the receiver POSITIONALLY, and "the binding rule applies at any nesting
// depth". For a `Pair<int, string>` receiver under `extension Pair<V, K>`
// over `class Pair<K, V>`, the block's `V` is `int` and its `K` is `string`,
// so `this.b` (Pair's `V`) is the block's `K`: a `string`.
//
// Codegen keeps ONE name-keyed substitution while it lowers an extension
// body: the BLOCK's binding (`V -> int`, `K -> string`). The receiver
// CLASS's own parameter names are added only where they do not collide with
// the block's, so under a permuted head they ALL collide and a class-owned
// parameter reference (`this.b`'s `V`) was read out of the BLOCK's map —
// `V -> int`. The VALUE was already right (#10151 gave `this` the head's
// static type, so `Emitter::fieldAddr` binds the class's parameters by
// POSITION and loads the field at the right offset and width), but the
// hole's TYPE was still the name-bound one.
//
// MEASURED on the base (r44-c59-10151 @ d41987c74): `$"{this.b}"` printed a
// garbage integer (`2463424`) — the hole picked `int`'s formatter (`%d`) and
// printed the string POINTER as a decimal.
//
// The fix re-binds the receiver class's parameters from the HEAD's arguments
// — the same binding `fieldAddr` installs — and re-substitutes the hole's
// type through it, so the hole's type and the field's value agree by
// construction.
//
// FAIL-WITHOUT / PASS-WITH: every row below is RED on the base and GREEN
// with the fix.
//
// The issue's own repro reads the field `this.b` through a PROPERTY
// (`this.Bv`); that property read is a DIFFERENT #10151 residual (the
// getter's own specialization binds the class's parameters by NAME, so the
// string field is loaded with an `i32` width) and is filed separately — the
// rows below therefore read the FIELD, so their stdout is deterministic.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

// The extended class, shared by every row. Its parameter names (`K`, `V`)
// collide with the permuted head's, which is what makes the name-keyed
// binding read the wrong map.
const char* kPairClass =
    "module M;\n"
    "class Pair<K, V>\n"
    "  public a: K;\n"
    "  public b: V;\n"
    "  public constructor(x: K, y: V) a := x; b := y; end;\n"
    "end Pair;\n";

// One program: the class, an extension block over it (`head` spells the
// block's own parameters), and a `Main` body.
std::string program(const std::string& head, const std::string& methods,
                    const std::string& body) {
    return std::string(kPairClass) +
           "extension " + head + "\n" +
           methods +
           "end;\n"
           "class C\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

}  // namespace

// The issue's own repro: the hole `$"{this.b}/{this.a}"` beside the plain
// field read `this.b`, under `extension Pair<V, K>` over `class Pair<K, V>`.
// RED on the base: printed `2463424/4` (the string pointer formatted as an
// `int`) instead of `hello/4`.
BEZEL_TEST(generic_extension_permuted_head_interpolation_10169,
           permuted_head_interpolation_hole_uses_positional_field_type_spec_26_4) {
    didNotCrash(runAot(program(
                    "Pair<V, K>",
                    "  public method F(): K => this.b;\n"
                    "  public method S(): string => $\"{this.b}/{this.a}\";\n",
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    Console.WriteLine(p.F());\n"
                    "    Console.WriteLine(p.S());\n")),
                0, "hello\nhello/4\n");
}

// A hole on the CLASS's `K`-typed field (`a`). The receiver's FIRST argument
// is a `string`, so the positional binding (`this.a` is the head's FIRST
// argument) and the name binding (the block's `K`) disagree.
// RED on the base: printed a garbage integer instead of `x`.
BEZEL_TEST(generic_extension_permuted_head_interpolation_10169,
           permuted_head_interpolation_hole_on_k_typed_field_spec_26_4) {
    didNotCrash(runAot(program(
                    "Pair<V, K>",
                    "  public method Ka(): string => $\"{this.a}\";\n",
                    "    using var p := new Pair<string, int>(\"x\", 7);\n"
                    "    Console.WriteLine(p.Ka());\n")),
                0, "x\n");
}

// A hole on the CLASS's `V`-typed field (`b`), under a PARTLY OVERLAPPING
// head (`extension Pair<V, X>`: only Pair's `V` spelling is reused, at Pair's
// FIRST position). `this.b` (Pair's `V`) is the head's SECOND argument, so
// the positional binding and the name binding (the block's `V`) disagree.
// RED on the base: printed a garbage integer instead of `hello`.
BEZEL_TEST(generic_extension_permuted_head_interpolation_10169,
           permuted_head_interpolation_hole_on_v_typed_field_spec_26_4) {
    didNotCrash(runAot(program(
                    "Pair<V, X>",
                    "  public method Vb(): string => $\"{this.b}\";\n",
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    Console.WriteLine(p.Vb());\n")),
                0, "hello\n");
}

// A NESTED hole: the hole inside an interpolation that is itself a hole's
// operand, and a hole wrapped in literal text. RED on the base: both printed
// a garbage integer instead of `hello`.
BEZEL_TEST(generic_extension_permuted_head_interpolation_10169,
           permuted_head_nested_interpolation_hole_spec_26_4) {
    didNotCrash(runAot(program(
                    "Pair<V, K>",
                    "  public method N1(): string => $\"[{this.b}]\";\n"
                    "  public method N2(): string => $\"{$\"{this.b}\"}\";\n",
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    Console.WriteLine(p.N1());\n"
                    "    Console.WriteLine(p.N2());\n")),
                0, "[hello]\nhello\n");
}

// The holes 200 times under the checked oracle: every rendered string is
// released exactly once. RED on the base (the hole rendered the string
// POINTER as an integer, so the row's stdout was the garbage integer).
BEZEL_TEST(generic_extension_permuted_head_interpolation_10169,
           permuted_head_interpolation_holes_loop_200_no_leak_spec_26_4) {
    const JitResult r = runAotChecked(program(
        "Pair<V, K>",
        "  public method S(): string => $\"{this.b}/{this.a}\";\n",
        "    var n := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var p := new Pair<int, string>(4, \"hello\");\n"
        "      if p.S() = \"hello/4\" then\n"
        "        n := n + 1;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}
