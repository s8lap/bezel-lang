// Regression tests for #11455: the entries of sema/IfaceBound.hpp that belong to
// a node that is freed (a re-parsed copy that the importer does not take), and
// the bound of a call that continues a `?.` chain.
//
// Spec §14.2: a member of a type parameter is read at its bound; §7.5: the rest
// of a `?.` chain is the same access.

#include "ast/Node.hpp"
#include "sema/IfaceBound.hpp"
#include "sema/TypeRef.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using namespace bezel;
using bezel::test::runAot;

BEZEL_TEST(iface_bound_declined_copy_11455,
           only_the_entries_of_a_copy_that_is_taken_stay_spec_14_2) {
    sema::clearIfaceBounds();
    const ast::CallExpr before, declined, taken;
    const sema::TypeRef bound;
    sema::setIfaceBound(&before, &bound);
    {
        sema::ReparsedBounds copy;
        sema::setIfaceBound(&declined, &bound);
    }
    {
        sema::ReparsedBounds copy;
        sema::setIfaceBound(&taken, &bound);
        copy.keep();
    }
    BEZEL_EXPECT_TRUE(sema::ifaceBound(&before) == &bound);
    BEZEL_EXPECT_TRUE(sema::ifaceBound(&declined) == nullptr);
    BEZEL_EXPECT_TRUE(sema::ifaceBound(&taken) == &bound);
    sema::clearIfaceBounds();
}

BEZEL_TEST(iface_bound_declined_copy_11455,
           chain_continuation_reaches_each_bounds_own_member_spec_7_5) {
    auto r = runAot(R"BZ(module M;
import System;
public interface IA<T>
  method Get(v: T): int;
end IA;
public class Impl: IA<string>, IA<int>
  public constructor() end constructor;
  public method Get(v: string): int return v.Length; end Get;
  public method Get(v: int): int return v + 100; end Get;
end Impl;
public class Hold<E> where E: IA<int>, IA<string>
  private _e: E;
  public constructor(e: E) _e := e; end constructor;
  public property Item: E => _e;
end Hold;
public class P
  static method D<E>(h: Hold<E>?): string where E: IA<int>, IA<string>
    return (h?.Item.Get("abcd") ?? 0).ToString() + "," + (h?.Item.Get(5) ?? 0).ToString();
  end D;
  public static method Main(): int
    using var a := new Impl();
    using var h := new Hold<Impl>(a);
    Console.WriteLine(D<Impl>(h));
    return 0;
  end Main;
end P;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4,105\n");
}
