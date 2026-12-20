// Sema — issue #10152 (§26.4 *Type-parameter binding*, §26.1, §5.1, v0.363):
// inside an extension block whose head binds a CONCRETE type at one argument
// position (`extension Pair<K, int>` over `class Pair<K, V>`), a member of the
// extended type read through `this` kept the extended type's parameter
// spelling (`V`) instead of the head's concrete argument (`int`), so a
// well-typed body was REFUSED.
//
// THE SPEC. §26.1 (v0.363): "Inside the block, methods and computed
// properties are written as if they were instance members. `this` refers to the
// receiver." §26.4 (v0.363): the head names the extended type AT THE
// BLOCK-LEVEL PARAMETERS, and "a concrete instantiation is written with
// keyword/primitive types, qualified names, or generic instantiations
// (`extension IEnumerable<int>`, `extension IEnumerable<Array<byte>>`), none of
// which are bare single-segment identifiers". So under `extension Pair<K, int>`
// the receiver `this` is `Pair<K, int>` — the block's fresh `K` at position 0
// and the CONCRETE `int` at position 1 — and `this.b` (the extended type's
// `V` at position 1) IS an `int`. `F(): int => this.b` is therefore
// well-typed, and §5.1's conversion table (a type parameter converts only to
// `Object` and to the bounds its constraints guarantee) is never reached.
//
// THE DEFECT (MEASURED on r30-c1 @ 860efdcc8). `this` carries no exprType —
// it is deliberately left untyped (#4238's comment) — so the member-access
// substitution (`ExprTC::substituteMemberType`) had no receiver generic
// arguments and returned the member's DECLARED type unchanged: the extended
// type's own `V`. The body was then refused with
//
//   the returned value has a type that is not implicitly convertible to the
//   target type (§5.1): `V` is a type parameter, and a generic body converts
//   a type-parameter value only to `Object` and to the bounds its constraints
//   guarantee (§5.1, §14.2) — never to a primitive
//
// — a FALSE REJECTION of a program §26.4 admits.
//
// THE FIX substitutes the extended type's parameter at each CONCRETE head
// position by that position's head argument (the head instantiation is what
// `this` is), leaving the BINDING positions alone — there the extended type's
// parameter and the block's fresh parameter are ONE type (§26.4 binds them
// positionally) and the member-access spelling the compiler keeps is already
// the one the identity machinery reads.
//
// FAIL-WITHOUT / PASS-WITH: every row below is RED on the base (r30-c1) and
// GREEN with the fix. The all-binding head (`extension Pair<K, V>`) and the
// typed-receiver twin are GREEN on the base and live in the conformance corpus
// candidates, not here.
//
// FIX-FORWARD (the review's F2/F4). §26.4's OWN parenthetical — the paragraph
// the fix cites — says: "each bare single-segment non-nullable identifier
// introduces a fresh block-level type parameter — always, shadowing any
// same-named type in scope (the compiler warns on such shadowing; **a §3.4
// reserved name there — `extension IEnumerable<String>` — declares a type
// parameter that §3.4 rejects at the declaration**, so write the keyword,
// `extension IEnumerable<string>`)". So a §3.4 PascalCase ALIAS (`String`,
// `Int32`, …) in a head argument position is a BARE IDENTIFIER: it BINDS, the
// position is a BINDING position, and the member keeps the extended type's own
// parameter — the program is REFUSED. The first fix read the alias as a
// CONCRETE instantiation (it asked `primitiveFromName`, which maps the
// aliases too), so `extension Pair<K, String>` compiled and ran (printing
// "hello") — a SILENT ACCEPTANCE INVERSION of a program §26.4 requires to be
// rejected. `Object` is the root and has no lowercase keyword alias (§3.4:
// "there is no `object` spelling"), and a type parameter named `Object`
// shadows the root (§8.1 / §2.7, fix #8008) — so it binds too, which is what
// the RESOLVER already did (the review's F4: the two readers disagreed).
// The LAST row below (the reserved alias) is RED on the fix-forward's parent
// commit and GREEN with it.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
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

// The extended class and the partly concrete block, shared by every row.
// §26.4's head: position 0 binds the block's fresh `K`; position 1 is the
// CONCRETE `int`.
const char* kPairInt =
    "module M;\n"
    "class Pair<K, V>\n"
    "  public a: K;\n"
    "  public b: V;\n"
    "  public constructor(x: K, y: V) a := x; b := y; end;\n"
    "end Pair;\n"
    "extension Pair<K, int>\n"
    "  public method F(): int => this.b;\n"
    "end;\n";

std::string withMain(const std::string& body) {
    return std::string(kPairInt) +
           "class C\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

}  // namespace

// The issue's repro, with the call that reads the value out. RED on the base:
// the program is REFUSED with §5.1's "the returned value has a type that is
// not implicitly convertible to the target type" (`V` is a type parameter).
// The `7` is the RECEIVER's value, so only a correct head instantiation can
// produce it.
BEZEL_TEST(extension_concrete_head_member_type_10152,
           concrete_head_this_member_is_the_head_argument_spec_26_4) {
    didNotCrash(runAot(withMain(
                    "    using var p := new Pair<string, int>(\"a\", 7);\n"
                    "    Console.WriteLine(p.F());\n")),
                0, "7\n");
}

// The same shape with a CONCRETE head argument that is not `int`: the
// substitution is by the head's ARGUMENT, not by a fixed type. The `hello` is
// the receiver's own value at the concrete position.
BEZEL_TEST(extension_concrete_head_member_type_10152,
           concrete_head_string_argument_is_substituted_spec_26_4) {
    didNotCrash(runAot(
                    "module M;\n"
                    "class Pair<K, V>\n"
                    "  public a: K;\n"
                    "  public b: V;\n"
                    "  public constructor(x: K, y: V) a := x; b := y; end;\n"
                    "end Pair;\n"
                    "extension Pair<K, string>\n"
                    "  public method F(): string => this.b;\n"
                    "end;\n"
                    "class C\n"
                    "  public static method Main(): int\n"
                    "    using var p := new Pair<int, string>(7, \"hello\");\n"
                    "    Console.WriteLine(p.F());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end C;\n"),
                0, "hello\n");
}

// The concrete position's value is read as the CONCRETE type, so the ordinary
// operations on it apply: `this.b + 1` is an `int` addition (§5.1), not a
// type-parameter addition. RED on the base: refused (the source is the type
// parameter `V`).
BEZEL_TEST(extension_concrete_head_member_type_10152,
           concrete_head_member_supports_the_concrete_operations_spec_26_4) {
    didNotCrash(runAot(
                    "module M;\n"
                    "class Pair<K, V>\n"
                    "  public a: K;\n"
                    "  public b: V;\n"
                    "  public constructor(x: K, y: V) a := x; b := y; end;\n"
                    "end Pair;\n"
                    "extension Pair<K, int>\n"
                    "  public method F(): int => this.b + 1;\n"
                    "end;\n"
                    "class C\n"
                    "  public static method Main(): int\n"
                    "    using var p := new Pair<string, int>(\"a\", 7);\n"
                    "    Console.WriteLine(p.F());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end C;\n"),
                0, "8\n");
}

// The nested shape: the extended type's member that mentions the parameter at
// the CONCRETE position (`owned Array<V>`) is read at the head's argument, so
// the block's own `owned Array<int>` signature matches it. RED on the base:
// refused (§5.1, the source is the type parameter `V`).
BEZEL_TEST(extension_concrete_head_member_type_10152,
           concrete_head_nested_member_type_is_substituted_spec_26_4) {
    didNotCrash(runAot(
                    "module M;\n"
                    "class Pair<K, V>\n"
                    "  public a: K;\n"
                    "  public b: V;\n"
                    "  public constructor(x: K, y: V) a := x; b := y; end;\n"
                    "  public method Arr(): owned Array<V>\n"
                    "    var r := new Array<V>(1, this.b);\n"
                    "    return r;\n"
                    "  end Arr;\n"
                    "end Pair;\n"
                    "extension Pair<K, int>\n"
                    "  public method F(): owned Array<int> => this.Arr();\n"
                    "end;\n"
                    "class C\n"
                    "  public static method Main(): int\n"
                    "    using var p := new Pair<string, int>(\"a\", 7);\n"
                    "    using var r := p.F();\n"
                    "    Console.WriteLine(r[0]);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end C;\n"),
                0, "7\n");
}

// The nested shapes 200 times under the checked oracle: every built array and
// every retained string is released exactly once. RED on the base (the
// program is refused, so the loop never runs).
BEZEL_TEST(extension_concrete_head_member_type_10152,
           concrete_head_nested_shapes_loop_200_no_leak_spec_26_4) {
    const JitResult r = runAotChecked(withMain(
        "    var n := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var p := new Pair<string, int>(\"a\", i);\n"
        "      if p.F() = i then\n"
        "        n := n + 1;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// The §3.4 PascalCase ALIAS in a head argument position is NOT a keyword
// spelling, so it does not name a CONCRETE instantiation: §26.4's own
// parenthetical says a §3.4 reserved name there "declares a type parameter
// that §3.4 rejects at the declaration". The position therefore BINDS, the
// extended type's own parameter (`V`) stands, and the body is REFUSED (§5.1:
// a type parameter converts only to `Object` and to the bounds its constraints
// guarantee).
//
// RED without the fix-forward: the alias was read as a CONCRETE
// instantiation, so this program COMPILED and RAN (printing "hello") — the
// silent acceptance inversion the review's F2 names. The refusal it gets is
// the §5.1 one, not §3.4's declaration rejection: the compiler does not
// implement §3.4's "a type parameter named one of them is a compile error at
// the declaration" anywhere (a gap of its own, #8115's family).
BEZEL_TEST(extension_concrete_head_member_type_10152,
           reserved_alias_head_argument_is_refused_spec_26_4) {
    const JitResult r = runAot(
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "end Pair;\n"
        "extension Pair<K, String>\n"
        "  public method F(): string => this.b;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<string, string>(\"a\", \"hello\");\n"
        "    Console.WriteLine(p.F());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "is not implicitly convertible to the target type"));
}
