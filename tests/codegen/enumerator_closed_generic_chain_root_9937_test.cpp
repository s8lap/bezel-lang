// Regression tests for issue #9937 -- a generic enumerator LEAF under a
// generically-rooted base (`Leaf<U>: Mid`, `Mid: AbsG<string>`) returned
// through a helper whose declared return names only `AbsG<string>` reached
// the #9908 trap ("enumerator object of a class this IEnumerable<T> view or
// for-in was not compiled to drive") in a single-module program.
//
// WHAT THE DOCUMENTS REQUIRE: spec §29.2 (v0.361): the `for` desugaring
// drives `__enumerator.MoveNext()` / `.Current`, which dispatch virtually to
// the object's own members; stdlib §5 says the same of the `IEnumerable<T>`
// view. Spec §14.2: a member inherited from a generic base runs at the
// bindings of the subclass's base clause (`Mid: AbsG<string>` fixes `T`).
//
// THE DEFECT: `possibleEnumeratorClasses` left every class with a generic
// ANCESTOR out of the `isA` roots, so `Mid` (non-generic, one descriptor) was
// no root, `AbsG<T>` is generic, and a `Leaf<int>` object matched no arm and
// no root. THE FIX: a NON-generic class with closed generic ancestors is a
// root: an object of any subclass is an `isA` of it, `Current` is read
// through the vtable slot, and a non-virtual `MoveNext` (declared on the
// generic ancestor) is built at the root's ancestor bindings
// (`enumeratorRootCallees`), for the view and for the `for`-in alike.
// Every row is RED on the base (r30-c1 @ de3cd8db0 plus the #9935 / #9838
// fixes): exit 134 with the #9908 assertion.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro, 200x with the sum checked each round.
BEZEL_TEST(enumerator_closed_generic_chain_root_9937, leaf_under_generic_root_via_helper_200x) {
    expectClean(R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<long>
  protected _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public abstract readonly property Current: long;
end AbsG;
public class Mid: AbsG<string>
  public constructor() end constructor;
  public override property Current: long => 4000000000L + _i;
end Mid;
public class Leaf<U>: Mid
  public constructor() end constructor;
  public override property Current: long => 6000000000L + _i;
end Leaf;
public class Src: IEnumerable<long>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  private method Mk1(): owned AbsG<string>
    return new Leaf<int>();
  end Mk1;
  public virtual method GetEnumerator(): owned IEnumerator<long>
    if _k = 0 then return new Mid(); end if;
    return Mk1();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      line := "";
      for var k in 0..<2 do
        var d: IEnumerable<long> := new Src(k);
        var n: long := 0;
        for var x in d do n := n + x; end for;
        line := line + n.ToString() + " ";
      end for;
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        "16000000010 24000000010 \n");
}

// The same shape with a generic base whose `T`-typed field comes BEFORE the
// counter, so `MoveNext` (non-virtual, declared on `AbsG<T>`) reads `_i` at an
// offset that depends on `T = string`: the root drives `AbsG<string>.MoveNext`
// built at the base clause's bindings, not the erased `T -> i32` template.
// Driven by the `for`-in AND by the stdlib §5 terminals over the view.
BEZEL_TEST(enumerator_closed_generic_chain_root_9937, root_move_next_at_closed_base_bindings_view_and_for_in_200x) {
    expectClean(R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<string>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public abstract readonly property Current: string;
end AbsG;
public class Mid: AbsG<string>
  public constructor(t: string) base(t); end constructor;
  public override property Current: string => "mm";
end Mid;
public class Leaf<U>: Mid
  public constructor(t: string) base(t); end constructor;
  public override property Current: string => "LL";
end Leaf;
public class Src: IEnumerable<string>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  private method Mk1(): owned AbsG<string>
    return new Leaf<int>("q");
  end Mk1;
  public virtual method GetEnumerator(): owned IEnumerator<string>
    if _k = 0 then return new Mid("p"); end if;
    return Mk1();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      line := "";
      for var k in 0..<2 do
        var d: IEnumerable<string> := new Src(k);
        var n: int := 0;
        var last := "";
        for var x in d do n := n + x.Length; last := x; end for;
        line := line + n.ToString() + last + " " + d.Count().ToString() + d.First() + " ";
      end for;
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        "6mm 3mm 6LL 3LL \n");
}
