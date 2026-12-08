// Codegen — generic extension-block specialisation cluster (R45 lane
// `r45-c-extblock`): #10243, #10242, #10233, #10211 (§26.4 *Type-parameter
// binding*, §12, §14.1, v0.361).
//
// §26.4: the head's bare identifiers bind fresh block parameters, bound by the
// receiver POSITIONALLY, and "the binding rule applies at any nesting depth".
// Codegen keeps ONE name-keyed substitution while it lowers an extension body
// -- the BLOCK's -- while a member's declared type is written in its OWNER's
// vocabulary, so a read of a class-owned parameter through `this`, `base`, or a
// chain `this.p` resolved by NAME through the block's map picked the wrong
// instantiation under a permuted head, an unrelated one under a nested head,
// and none under a partly concrete generic base. The fix types a
// `this` / `base`-rooted chain by `extensionChainType`
// (src/codegen/LlvmBackend_ExtHeadThis.hpp): each step's owner is bound
// positionally, or through the inheritance clause for an inherited member.
//
// FAIL-WITHOUT / PASS-WITH: every row is RED on the base (r30-c1) and GREEN
// with the fix; each row's comment names the base's symptom.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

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

}  // namespace

// #10243: `extension Pair<Box<T>, U>` binds T and U at nested depth (§26.4 "at 
// any nesting depth"). RED on the base: IR verification failed (`ret i32` in a 
// function returning `ptr`: the erased template read `this.Av` at the 
// placeholder).
BEZEL_TEST(generic_extension_block_binding_r45,
           nested_depth_head_property_and_method_reads_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Box<T>\n"
        "  public v: T;\n"
        "  public constructor(x: T) v := x; end;\n"
        "end Box;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "  public property Av: K => this.a;\n"
        "  public property Bv: V => this.b;\n"
        "end Pair;\n"
        "extension Pair<Box<T>, U>\n"
        "  public method S(): string => $\"{this.b}/{this.Bv}\";\n"
        "  public method F(): Box<T> => this.Av;\n"
        "  public method G(): U => this.Bv;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var bx := new Box<int>(4);\n"
        "    using var p := new Pair<Box<int>, string>(bx, \"hello\");\n"
        "    Console.WriteLine(p.S());\n"
        "    Console.WriteLine(p.F().v);\n"
        "    Console.WriteLine(p.G());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello/hello\n4\nhello\n");
}

// #10243 (the head names collide with the class's own: `extension Pair<Box<K>, 
// V>`). RED on the base: IR verification failed.
BEZEL_TEST(generic_extension_block_binding_r45,
           nested_depth_head_colliding_names_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Box<T>\n"
        "  public v: T;\n"
        "  public constructor(x: T) v := x; end;\n"
        "end Box;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "  public property Av: K => this.a;\n"
        "  public property Bv: V => this.b;\n"
        "end Pair;\n"
        "extension Pair<Box<K>, V>\n"
        "  public method S(): string => $\"{this.b}/{this.Bv}\";\n"
        "  public method F(): Box<K> => this.Av;\n"
        "  public method G(): V => this.Bv;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var bx := new Box<int>(4);\n"
        "    using var p := new Pair<Box<int>, string>(bx, \"hello\");\n"
        "    Console.WriteLine(p.S());\n"
        "    Console.WriteLine(p.F().v);\n"
        "    Console.WriteLine(p.G());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello/hello\n4\nhello\n");
}
