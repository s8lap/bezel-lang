// fix #10106 (§26.4 *Type-parameter binding*, §5.1, §3.6 rule 2, v0.361) —
// across a module boundary, a spelling a PERMUTED extension head shares with
// the imported extended type's own parameters is attributed by its BINDER.
//
// §26.4: the head's bare identifiers bind fresh block parameters "always,
// shadowing any same-named type in scope", and each member reads as a
// generic method "that declares the block's parameters before its own —
// bound by the receiver". So over `class Pair<K, V>`, `extension Pair<V, K>`
// binds the block's `V` at argument position 0 (Pair's `K`) and the block's
// `K` at position 1 (Pair's `V`). `this.GetA()` returns Pair's `K` — the
// block's `V`. §5.1 lists no conversion between two type parameters, so
// `F(): K => this.GetA()` is a compile error and `F(): V => this.GetA()` is
// the identity.
//
// The refuted first attempt attributed the spelling by whether its type
// node's byte OFFSET fell inside the extension declaration's span. Spans
// carry no file id, and an imported generic class's member signatures are
// re-parsed with the LIBRARY's offsets — so an importer block long enough to
// cover the library member's offset (the 200 padding methods below) read
// `GetA(): K` as the block's `K` and REJECTED the correct `F(): V`, while it
// still admitted the wrong `F(): K` (review rev-c43). The library pads its
// class with comment lines so that `GetA` sits past offset 2400, well inside
// the padded importer block's span.
//
// The oracle is `runAotModules` (fork-isolated Driver::compileFile per module
// + clang link + native exec).

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::diagnosticMessageContains;

namespace {

// The library: the generic class, its member signatures past offset 2400.
std::string library() {
    std::string pad;
    for (int i = 0; i < 40; ++i)
        pad += "// padding line so the class members sit at a large offset.\n";
    return "module L2;\n" + pad +
           "public class Pair<K, V>\n"
           "  public a: K;\n"
           "  public b: V;\n"
           "  public constructor(x: K, y: V) a := x; b := y; end;\n"
           "  public method GetA(): K => this.a;\n"
           "  public method SetA(x: K) this.a := x; end;\n"
           "  public method Both<U>(u: U, k: K): K => k;\n"
           "end Pair;\n";
}

// The importer: `extension Pair<V, K>` holding `members`, optionally padded
// with 200 one-line methods so the block's span covers the library's member
// offsets.
std::string importer(const std::string& members, bool padded) {
    std::string pad;
    if (padded)
        for (int i = 1; i <= 200; ++i)
            pad += "  public method Pad" + std::to_string(i) +
                   "(): int => " + std::to_string(i) + ";\n";
    return "module A;\nimport System;\nimport L2;\n"
           "extension Pair<V, K>\n" + pad + members +
           "end;\n"
           "class C\n"
           "  public static method Main(): int\n"
           "    var p := new Pair<int, string>(7, \"s\");\n"
           "    Console.WriteLine($\"{p.a}\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

JitResult xmod(const std::string& members, bool padded) {
    return bezel::test::runAotModules(
        {ModuleSource{"L2", library()},
         ModuleSource{"A", importer(members, padded)}},
        "A");
}

// Rejected with the §5.1 type-parameter arm's wording, naming the two block
// parameters.
void expectRejected(const std::string& members, bool padded,
                    const char* fromParam, const char* toParam) {
    JitResult r = xmod(members, padded);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    const std::string needle =
        std::string("the type parameter `") + fromParam +
        "` is not implicitly convertible to the type parameter `" + toParam +
        "`";
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
}

}  // namespace

// The wrong program over a SHORT block: Pair's `K` (the block's `V`, position
// 0) returned at the block's `K` (position 1).
//
// FAILS WITHOUT THE FIX: compiles, runs and prints 7 — no diagnostic.
BEZEL_TEST(xmod_extension_permuted_head_10106,
           imported_member_at_other_position_short_block_rejected_spec_26_4) {
    expectRejected("  public method F(): K => this.GetA();\n", false, "V", "K");
}

// The same wrong program over a PADDED block, whose span covers the
// library's member offsets.
//
// FAILS WITHOUT THE FIX: compiles, runs and prints 7 — no diagnostic (and the
// refuted offset attribution admitted it too).
BEZEL_TEST(xmod_extension_permuted_head_10106,
           imported_member_at_other_position_padded_block_rejected_spec_26_4) {
    expectRejected("  public method F(): K => this.GetA();\n", true, "V", "K");
}

// BOUNDARY CONTROL (green on the base; red under the refuted offset
// attribution, which rejected all three with "the type parameter `K` is not
// implicitly convertible to the type parameter `V`"): over the PADDED block,
// the imported members at the SAME position are the identity (§5.1) and must
// be admitted — a return, an argument, and a generic member's result.
BEZEL_TEST(xmod_extension_permuted_head_10106,
           imported_members_at_same_position_padded_block_admitted_spec_26_4) {
    JitResult r = xmod(
        "  public method F(): V => this.GetA();\n"
        "  public method G(x: V) this.SetA(x); end;\n"
        "  public method H(x: V): V => this.Both<int>(1, x);\n",
        true);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}
