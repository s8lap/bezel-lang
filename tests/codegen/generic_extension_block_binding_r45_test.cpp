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
// `this` / `base`-rooted chain by `Emitter::extensionReceiverChainType`
// (src/codegen/LlvmBackend_Layout.cpp): each step's owner is bound
// positionally, or through the inheritance clause for an inherited member.
//
// FAIL-WITHOUT / PASS-WITH: every row is RED on the base (r30-c1) and GREEN
// with the fix; each row's comment names the base's symptom. The #10435 rows
// at the end are the exception: they pin a REGRESSION the first version of
// the fix introduced (GREEN on r30-c1, RED on that version, GREEN after the
// fix-forward).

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

// #10243 (an inherited generic base whose clause permutes the parameters: 
// `class Der<A, B>: Base<B, A>`, `extension Der<Box<T>, U>`). RED on the base: 
// IR verification failed.
BEZEL_TEST(generic_extension_block_binding_r45,
           nested_depth_head_through_permuted_inheritance_clause_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Box<T>\n"
        "  public v: T;\n"
        "  public constructor(x: T) v := x; end;\n"
        "end Box;\n"
        "class Base<P, Q>\n"
        "  public x: P;\n"
        "  public y: Q;\n"
        "  public constructor(a: P, b: Q) x := a; y := b; end;\n"
        "  public property Yv: Q => this.y;\n"
        "  public property Xv: P => this.x;\n"
        "end Base;\n"
        "class Der<A, B>: Base<B, A>\n"
        "  public constructor(a: A, b: B) base(b, a); end;\n"
        "end Der;\n"
        "extension Der<Box<T>, U>\n"
        "  public method S(): string => $\"{this.x}/{this.Xv}\";\n"
        "  public method F(): Box<T> => this.y;\n"
        "  public method G(): Box<T> => this.Yv;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var bx := new Box<int>(4);\n"
        "    using var d := new Der<Box<int>, string>(bx, \"hello\");\n"
        "    Console.WriteLine(d.S());\n"
        "    Console.WriteLine(d.F().v);\n"
        "    Console.WriteLine(d.G().v);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello/hello\n4\n4\n");
}

// #10242 (§14.1, §12): a member inherited from `class D<A>: Base<string, A>` 
// is typed by the base clause (`x: P` is a `string`). RED on the base: IR 
// verification failed.
BEZEL_TEST(generic_extension_block_binding_r45,
           partly_concrete_generic_base_inherited_field_spec_14_1) {
    const std::string source =
        "module M;\n"
        "class Base<P, Q>\n"
        "  public x: P;\n"
        "  public y: Q;\n"
        "  public constructor(a: P, b: Q) x := a; y := b; end;\n"
        "  public property Yv: Q => this.y;\n"
        "  public property Xv: P => this.x;\n"
        "end Base;\n"
        "class D<A>: Base<string, A>\n"
        "  public constructor(a: A) base(\"fixed\", a); end;\n"
        "end D;\n"
        "extension D<T>\n"
        "  public method G(): string => $\"{this.x}\";\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var d := new D<int>(7);\n"
        "    Console.WriteLine(d.G());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "fixed\n");
}

// #10242 (the same, through every member kind: field, property, an 
// interpolation hole over each, a method call). RED on the base: IR 
// verification failed.
BEZEL_TEST(generic_extension_block_binding_r45,
           partly_concrete_generic_base_inherited_members_spec_14_1) {
    const std::string source =
        "module M;\n"
        "class Base<P, Q>\n"
        "  public x: P;\n"
        "  public y: Q;\n"
        "  public constructor(a: P, b: Q) x := a; y := b; end;\n"
        "  public property Yv: Q => this.y;\n"
        "  public property Xv: P => this.x;\n"
        "  public method GetX(): P => this.x;\n"
        "end Base;\n"
        "class D<A>: Base<string, A>\n"
        "  public constructor(a: A) base(\"fixed\", a); end;\n"
        "end D;\n"
        "extension D<T>\n"
        "  public method G(): string => $\"{this.x}\";\n"
        "  public method H(): string => $\"{this.Xv}\";\n"
        "  public method I(): T => this.y;\n"
        "  public method J(): T => this.Yv;\n"
        "  public method K(): string => this.GetX();\n"
        "  public method L(): string => $\"{this.GetX()}/{this.y}/{this.Yv}\";\n"
        "  public method M(): string => this.Xv;\n"
        "  public method N(): string => this.x;\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var d := new D<int>(7);\n"
        "    Console.WriteLine(d.G());\n"
        "    Console.WriteLine(d.H());\n"
        "    Console.WriteLine(d.I());\n"
        "    Console.WriteLine(d.J());\n"
        "    Console.WriteLine(d.K());\n"
        "    Console.WriteLine(d.L());\n"
        "    Console.WriteLine(d.M());\n"
        "    Console.WriteLine(d.N());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "fixed\nfixed\n7\n7\nfixed\nfixed/7/7\nfixed\nfixed\n");
}

// #10233: a NESTED property read `this.p.Bv` and the nested field / property 
// reads in one hole, in a PERMUTED block. RED on the base: printed `hello` / 
// `hello/0/hello/0`, then a pointer fragment and an IR-verifier failure under 
// the #10198 mechanism.
BEZEL_TEST(generic_extension_block_binding_r45,
           permuted_block_nested_property_read_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "  public property Bv: V => this.b;\n"
        "  public property Av: K => this.a;\n"
        "end Pair;\n"
        "class Holder<K, V>\n"
        "  public p: Pair<V, K>;\n"
        "  public constructor(x: Pair<V, K>) p := x; end;\n"
        "end Holder;\n"
        "extension Holder<V, K>\n"
        "  public method F(): string => $\"{this.p.Bv}\";\n"
        "  public method F2(): string => $\"{this.p.Bv}/{this.p.Av}/{this.p.b}/{this.p.a}\";\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<string, int>(\"hello\", 4);\n"
        "    using var h := new Holder<int, string>(p);\n"
        "    Console.WriteLine(h.F());\n"
        "    Console.WriteLine(h.F2());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "4\n4/hello/4/hello\n");
}

// #10233 (a chain through a PROPERTY of the extended class and through a 
// second field of a differently-argumented instantiation). RED on the base.
BEZEL_TEST(generic_extension_block_binding_r45,
           permuted_block_nested_chain_through_property_and_sibling_fields_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "  public property Bv: V => this.b;\n"
        "  public property Av: K => this.a;\n"
        "end Pair;\n"
        "class Holder<K, V>\n"
        "  public p: Pair<V, K>;\n"
        "  public q: Pair<K, K>;\n"
        "  public constructor(x: Pair<V, K>, y: Pair<K, K>) p := x; q := y; end;\n"
        "  public property PP: Pair<V, K> => this.p;\n"
        "end Holder;\n"
        "extension Holder<V, K>\n"
        "  public method F(): string => $\"{this.p.Bv}/{this.p.Av}/{this.q.Bv}/{this.q.a}/{this.PP.Bv}/{this.PP.a}\";\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<string, int>(\"hello\", 4);\n"
        "    using var q := new Pair<int, int>(7, 8);\n"
        "    using var h := new Holder<int, string>(p, q);\n"
        "    Console.WriteLine(h.F());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "4/hello/8/7/4/hello\n");
}

// #10211: a member read on `base` in a PERMUTED block binds the base class's 
// parameters through the block's head. RED on the base: printed a pointer 
// fragment for `base.b`.
BEZEL_TEST(generic_extension_block_binding_r45,
           permuted_block_base_receiver_member_reads_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "end Pair;\n"
        "class P3<K, V> : Pair<K, V>\n"
        "  public constructor(x: K, y: V) base(x, y); end;\n"
        "end P3;\n"
        "extension P3<V, K>\n"
        "  public method B(): string => $\"{base.b}\";\n"
        "  public method T(): string => $\"{this.b}\";\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new P3<int, string>(4, \"hello\");\n"
        "    Console.WriteLine(p.B());\n"
        "    Console.WriteLine(p.T());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\nhello\n");
}

// #10211 (`base.b`, `base.Bv`, `base.a`, `base.Av` in one hole, and `this.b` / 
// `this.Bv`). RED on the base.
BEZEL_TEST(generic_extension_block_binding_r45,
           permuted_block_base_receiver_field_property_holes_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "  public property Bv: V => this.b;\n"
        "  public property Av: K => this.a;\n"
        "  public method GetB(): V => this.b;\n"
        "end Pair;\n"
        "class P3<K, V> : Pair<K, V>\n"
        "  public constructor(x: K, y: V) base(x, y); end;\n"
        "end P3;\n"
        "extension P3<V, K>\n"
        "  public method B(): string => $\"{base.b}/{base.Bv}/{base.a}/{base.Av}\";\n"
        "  public method T(): string => $\"{this.b}/{this.Bv}\";\n"
        "  public method U(): string => $\"{base.Bv}\";\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new P3<int, string>(4, \"hello\");\n"
        "    Console.WriteLine(p.B());\n"
        "    Console.WriteLine(p.T());\n"
        "    Console.WriteLine(p.U());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello/hello/4/4\nhello/hello\nhello\n");
}

// #10435 (§26.4, §26.1, v0.361): an extension method calling ANOTHER extension
// method of the same class from a block whose parameters are NAMED
// differently (`extension Box<T>` / `extension Box<U>`). Each block's head
// parameters are its own names; the callee's `this.v` must read the
// receiver's instantiation. RED on the first version of the chain walker
// (cb7a26e01): `b.G()` printed 0 — the callee's head was substituted through
// the caller's still-open `U` and laid `this.v` out at the `i32` placeholder.
BEZEL_TEST(generic_extension_block_binding_r45,
           ext_calls_other_block_renamed_param_field_10435_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Box<T>\n"
        "  public v: T;\n"
        "  public constructor(x: T) v := x; end;\n"
        "end Box;\n"
        "extension Box<T>\n"
        "  public method F(): T => this.v;\n"
        "end;\n"
        "extension Box<U>\n"
        "  public method G(): U => this.F();\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var b := new Box<string>(\"hello\");\n"
        "    Console.WriteLine(b.F());\n"
        "    Console.WriteLine(b.G());\n"
        "    using var c := new Box<int>(5);\n"
        "    Console.WriteLine(c.G());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\nhello\n5\n");
}

// #10435: the same call shape through a PROPERTY getter and a §18.5 hole in
// the callee. RED on cb7a26e01: printed `0` / `0` for the `string` receiver.
BEZEL_TEST(generic_extension_block_binding_r45,
           ext_calls_other_block_property_and_hole_10435_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Box<T>\n"
        "  public v: T;\n"
        "  public constructor(x: T) v := x; end;\n"
        "  public property Pv: T => this.v;\n"
        "end Box;\n"
        "extension Box<T>\n"
        "  public method F(): T => this.Pv;\n"
        "  public method F2(): string => $\"{this.v}\";\n"
        "end;\n"
        "extension Box<U>\n"
        "  public method G(): U => this.F();\n"
        "  public method G2(): string => this.F2();\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var b := new Box<string>(\"hello\");\n"
        "    Console.WriteLine(b.G());\n"
        "    Console.WriteLine(b.G2());\n"
        "    using var c := new Box<int>(5);\n"
        "    Console.WriteLine(c.G());\n"
        "    Console.WriteLine(c.G2());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\nhello\n5\n5\n");
}

// #10435: the callee's block is PERMUTED (`extension Pair<V, K>`) and the
// caller's block names the parameters `A`, `B`. RED on cb7a26e01: `p.T()`
// printed a pointer fragment instead of `hello`.
BEZEL_TEST(generic_extension_block_binding_r45,
           ext_calls_other_block_permuted_callee_10435_spec_26_4) {
    const std::string source =
        "module M;\n"
        "class Pair<K, V>\n"
        "  public a: K;\n"
        "  public b: V;\n"
        "  public constructor(x: K, y: V) a := x; b := y; end;\n"
        "end Pair;\n"
        "extension Pair<V, K>\n"
        "  public method F(): K => this.b;\n"
        "end;\n"
        "extension Pair<A, B>\n"
        "  public method T(): B => this.F();\n"
        "end;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var p := new Pair<int, string>(4, \"hello\");\n"
        "    Console.WriteLine(p.F());\n"
        "    Console.WriteLine(p.T());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    didNotCrash(runAot(source), 0, "hello\nhello\n");
}
