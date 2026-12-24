// #10969 / spec §26.5.1, v0.368: an extension member is a candidate "with
// block-level `where` clauses satisfied by the arguments inferred from the
// receiver". §26.4 decides a clause "as at an instantiation site (§14.2)", so
// a class that implements `IG<int>` does not satisfy `where T: IG<string>`.
//
// The filter compared the interface and ignored its type arguments. Each
// refused program below was admitted, and when it ran it read an int as a
// string or read past the end of an object.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// True when the call is refused because no block that applies has `Ext`.
bool refusedNoExtension(const std::string& src, const std::string& receiver) {
    auto r = runAot(src);
    if (r.ran) return false;
    const std::string want =
        "no extension method `Ext` on type `" + receiver + "`";
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(want) != std::string::npos)
            return true;
    return false;
}

const std::string kDecls =
    "module M; import System; "
    "interface IG<T> method G(): T; end IG; "
    "class Z: IG<int> public method G(): int => 5; end Z; "
    "class Bx<T> public V: int := 2; end Bx; ";

}  // namespace

BEZEL_TEST(extension_where_clause_type_argument_10969,
           class_implements_another_instantiation_spec_26_5_1) {
    BEZEL_EXPECT_TRUE(refusedNoExtension(
        kDecls +
            "extension Bx<T> where T: IG<string> "
            "  public method Ext(a: T): string => a.G(); "
            "end extension; "
            "public class Program "
            "  public static method Main(): int "
            "    using var z := new Z(); "
            "    using var b := new Bx<Z>(); "
            "    return b.Ext(z).Length; "
            "  end Main; "
            "end Program;",
        "Bx"));
}

// The bound names the block's own parameter. D inherits `IMake<B>`, so
// `a.Self()` returns a B, which the caller read as a D.
BEZEL_TEST(extension_where_clause_type_argument_10969,
           base_class_implements_it_at_its_own_type_spec_14_2) {
    BEZEL_EXPECT_TRUE(refusedNoExtension(
        "module M; import System; "
        "interface IMake<T> method Self(): T; end IMake; "
        "class B: IMake<B> "
        "  private Other: B?; "
        "  public method Link(o: B) this.Other := o; end Link; "
        "  public method Self(): B return this.Other ?? this; end Self; "
        "end B; "
        "class D: B public S: string := \"d\"; end D; "
        "class Bx<T> public V: int := 2; end Bx; "
        "extension Bx<T> where T: IMake<T> "
        "  public method Ext(a: T): T => a.Self(); "
        "end extension; "
        "public class Program "
        "  public static method Main(): int "
        "    using var plain := new B(); "
        "    using var d := new D(); "
        "    d.Link(plain); "
        "    using var b := new Bx<D>(); "
        "    return b.Ext(d).S.Length; "
        "  end Main; "
        "end Program;",
        "Bx"));
}

// The bound names another parameter of the block.
BEZEL_TEST(extension_where_clause_type_argument_10969,
           bound_names_another_parameter_of_the_block_spec_26_4) {
    BEZEL_EXPECT_TRUE(refusedNoExtension(
        kDecls +
            "class P2<K, V> public N: int := 2; end P2; "
            "extension P2<K, V> where V: IG<K> "
            "  public method Ext(a: V): K => a.G(); "
            "end extension; "
            "public class Program "
            "  public static method Main(): int "
            "    using var z := new Z(); "
            "    using var p := new P2<string, Z>(); "
            "    return p.Ext(z).Length; "
            "  end Main; "
            "end Program;",
        "P2"));
}

// Two blocks that differ only in the bound's type argument. The call was
// reported as ambiguous.
BEZEL_TEST(extension_where_clause_type_argument_10969,
           the_block_whose_clause_is_satisfied_is_chosen_spec_26_5_1) {
    auto r = runAot(
        kDecls +
        "extension Bx<T> where T: IG<string> "
        "  public method Ext(a: T): string => a.G(); "
        "end extension; "
        "extension Bx<T> where T: IG<int> "
        "  public method Ext(a: T): string => \"int \" + a.G().ToString(); "
        "end extension; "
        "public class Program "
        "  public static method Main(): int "
        "    using var z := new Z(); "
        "    using var b := new Bx<Z>(); "
        "    Console.WriteLine(b.Ext(z)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("int 5\n"));
}

// The receiver's argument is a type parameter: the constraints in scope decide
// (§14.2 *A type parameter as the type argument*), and `IG<int>` does not give
// `IG<string>`.
BEZEL_TEST(extension_where_clause_type_argument_10969,
           type_parameter_is_bounded_at_another_instantiation_spec_14_2) {
    BEZEL_EXPECT_TRUE(refusedNoExtension(
        kDecls +
            "extension Bx<T> where T: IG<string> "
            "  public method Ext(a: T): string => a.G(); "
            "end extension; "
            "public class Program "
            "  static method H<Q>(q: Q, b: Bx<Q>): string where Q: IG<int> "
            "    => b.Ext(q); "
            "  public static method Main(): int "
            "    using var z := new Z(); "
            "    using var b := new Bx<Z>(); "
            "    return H(z, b).Length; "
            "  end Main; "
            "end Program;",
        "Bx"));
}

// BOUNDARY CONTROL (green before the fix). §14.2 *Type-parameter bounds*: "`T`
// conforms to every interface that `U`'s own constraints guarantee". Under
// `where T: U where U: IK<U>` that is `IK<U>`, so the block `where V: IK<K>`
// applies to `P2<U, T>`. A fix that reads U's bound at T (`IK<T>`) INSTEAD of
// as it is written drops the block, and the call silently binds the
// `extension Object` member: 4 instead of 9. The first version of this fix
// (ee342b28d) did that.
BEZEL_TEST(extension_where_clause_type_argument_10969,
           chained_bound_is_read_as_written_spec_14_2) {
    auto r = runAot(
        "module M; import System; "
        "interface IK<T> method S(): T; end IK; "
        "class B: IK<B> public method S(): B => this; end B; "
        "class D: B public Z0: long := 5; end D; "
        "class P2<K, V> public N: int := 2; end P2; "
        "extension P2<K, V> where V: IK<K> "
        "  public method Ext(a: V): int return 9; end Ext; "
        "end extension; "
        "extension Object "
        "  public method Ext(a: Object): int return 4; end Ext; "
        "end extension; "
        "public class Program "
        "  static method H<T, U>(x: T, b: P2<U, T>): int "
        "    where T: U where U: IK<U> => b.Ext(x); "
        "  public static method Main(): int "
        "    using var d := new D(); "
        "    using var b := new P2<B, D>(); "
        "    Console.WriteLine(H<D, B>(d, b)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("9\n"));
}
