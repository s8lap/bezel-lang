// Codegen — issue #10151 (§26.4 *Type-parameter binding*, v0.361): a member
// of a generic extension block whose HEAD PERMUTES the extended class's
// parameter names (`extension Pair<V, K>` over `class Pair<K, V>`) read the
// receiver through `this` at the wrong instantiation.
//
// §26.4: the head's bare identifiers bind fresh block parameters, bound by
// the receiver POSITIONALLY, and "the binding rule applies at any nesting
// depth". For a `Pair<int, string>` receiver the block's `V` is `int` and its
// `K` is `string`; `this.b` (Pair's `V`) is therefore the block's `K`.
//
// Codegen keeps ONE name-keyed substitution while it lowers the body. The
// extension call site installs the block's binding (`V -> int, K -> string`)
// and adds the receiver class's own names only where they do not collide, so
// under a permuted head every `this`-receiver site (`fieldAddr`, a class
// method called on `this` in `lowerCallDispatch`) laid `this` out as
// `Pair<string, int>`: the field was read at the other slot's offset and
// width. MEASURED on the base: the issue repro printed two integers (a
// pointer fragment and a garbage int) instead of `hello` / `4`; a block
// body storing `this.b` into a `K` local failed IR verification; the nested
// shapes (`Array<K>` / `Pair<K, V>` built from `this` fields) SIGSEGV'd.
//
// The fix reads `this`'s static type in an extension body from the block's
// HEAD TypeRef (`extensionHeadThisType`), so the receiver class's parameters
// bind position by position to the head's arguments resolved through the
// block's binding — the same path a typed receiver (`q.b`, `q: Pair<V, K>`)
// already took, which was correct on the base.
//
// FAIL-WITHOUT / PASS-WITH: every row below is RED on the base (r30-c1) and
// GREEN with the fix. The unpermuted / renamed heads and the typed-parameter
// receiver are GREEN on the base and live in the conformance corpus
// candidates, not here.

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

// The extended class and the permuted block, shared by every row.
const char* kPair =
    "module M;\n"
    "class Pair<K, V>\n"
    "  public a: K;\n"
    "  public b: V;\n"
    "  public constructor(x: K, y: V) a := x; b := y; end;\n"
    "  public method Second(): V => this.b;\n"
    "end Pair;\n"
    "extension Pair<V, K>\n"
    "  public method F(): K => this.b;\n"
    "  public method G(): V => this.a;\n"
    "  public method B(): K\n"
    "    var t: K := this.b;\n"
    "    return t;\n"
    "  end B;\n"
    "  public method M2(): K => this.Second();\n"
    "  public method Arr(): owned Array<K>\n"
    "    var r := new Array<K>(2, this.b);\n"
    "    return r;\n"
    "  end Arr;\n"
    "  public method W(): owned Pair<K, V> => new Pair<K, V>(this.b, this.a);\n"
    "end;\n";

std::string withMain(const std::string& body) {
    return std::string(kPair) +
           "class C\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

}  // namespace

// The issue's own repro: expression-bodied members reading `this`'s fields.
// RED on the base: printed `134321` / `2457920` (a pointer fragment and a
// garbage int).
BEZEL_TEST(generic_extension_permuted_head_10151,
           permuted_head_this_field_reads_bind_by_position_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "end Pair;\n"
        "extension Pair<V, K>\n"
        "  public method F(): K => this.b;\n"
        "  public method G(): V => this.a;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<int, string>(4, \"hello\");\n"
        "    Console.WriteLine(p.F());\n"
        "    Console.WriteLine(p.G());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\n4\n");
}

// A PARTLY overlapping head: `extension Pair<V, X>` reuses only Pair's `V`
// spelling, at Pair's FIRST position. The block's `V` is the receiver's first
// argument and `X` its second, so `this.b` (Pair's `V`) is the block's `X`.
// RED on the base: printed a garbage int instead of `hello`.
BEZEL_TEST(generic_extension_permuted_head_10151,
           partly_overlapping_head_this_field_reads_bind_by_position_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "end Pair;\n"
        "extension Pair<V, X>\n"
        "  public method F(): X => this.b;\n"
        "  public method G(): V => this.a;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<int, string>(4, \"hello\");\n"
        "    Console.WriteLine(p.F());\n"
        "    Console.WriteLine(p.G());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\n4\n");
}

// A BLOCK body (the specialized-function path, not the inline one) storing
// `this.b` into a local of the block's `K`. RED on the base: IR verification
// failed (`ret i32` in a function returning `ptr`).
BEZEL_TEST(generic_extension_permuted_head_10151,
           permuted_head_block_body_this_field_into_block_param_local_spec_26_4) {
    didNotCrash(runAot(withMain(
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    Console.WriteLine(p.B());\n")),
                0, "hello\n");
}

// A class method called on `this` (`Second(): V`, Pair's `V` = the block's
// `K`). RED on the base: printed a pointer fragment instead of `hello`.
BEZEL_TEST(generic_extension_permuted_head_10151,
           permuted_head_class_method_on_this_binds_by_position_spec_26_4) {
    didNotCrash(runAot(withMain(
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    Console.WriteLine(p.M2());\n")),
                0, "hello\n");
}

// Nested: an `Array<K>` built from `this.b`. RED on the base: SIGSEGV.
BEZEL_TEST(generic_extension_permuted_head_10151,
           permuted_head_nested_array_of_block_param_from_this_spec_26_4) {
    didNotCrash(runAot(withMain(
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    using var arr := p.Arr();\n"
                    "    Console.WriteLine(arr[1]);\n")),
                0, "hello\n");
}

// Nested: a `Pair<K, V>` (the receiver's arguments swapped) built from both
// `this` fields. RED on the base: SIGSEGV.
BEZEL_TEST(generic_extension_permuted_head_10151,
           permuted_head_nested_swapped_pair_from_this_spec_26_4) {
    didNotCrash(runAot(withMain(
                    "    using var p := new Pair<int, string>(4, \"hello\");\n"
                    "    using var w := p.W();\n"
                    "    Console.WriteLine(w.a);\n"
                    "    Console.WriteLine(w.b);\n")),
                0, "hello\n4\n");
}

// #10152's shape, codegen half: CONCRETE head positions. `extension
// Pair<K, string>` (partly concrete) and `extension Pair<string, int>` (fully
// concrete, so no block binding is active) read `this` fields. RED on the
// base: the fully concrete block printed `0` / `3915808` for `x` / `7` (the
// receiver was laid out with Pair's parameters unbound).
BEZEL_TEST(generic_extension_permuted_head_10151,
           concrete_head_this_field_reads_bind_by_position_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "end Pair;\n"
        "extension Pair<K, string>\n"
        "  public method P() Console.WriteLine(this.b); end P;\n"
        "end;\n"
        "extension Pair<string, int>\n"
        "  public method Q() Console.WriteLine(this.a); Console.WriteLine(this.b); end Q;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<int, string>(4, \"hello\");\n"
        "    p.P();\n"
        "    using var q := new Pair<string, int>(\"x\", 7);\n"
        "    q.Q();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\nx\n7\n");
}

// The nested shapes 200 times under the checked oracle: every built
// `Array<K>` / `Pair<K, V>` and every retained string is released exactly
// once. RED on the base (SIGSEGV on the first iteration).
BEZEL_TEST(generic_extension_permuted_head_10151,
           permuted_head_nested_shapes_loop_200_no_leak_spec_26_4) {
    const JitResult r = runAotChecked(withMain(
        "    var n := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var p := new Pair<int, string>(i, \"hello\");\n"
        "      using var arr := p.Arr();\n"
        "      using var w := p.W();\n"
        "      if arr[1] = \"hello\" and w.a = \"hello\" and p.F() = \"hello\" then\n"
        "        n := n + w.b - i + 1;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}
