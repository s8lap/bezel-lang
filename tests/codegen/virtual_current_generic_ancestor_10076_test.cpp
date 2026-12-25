// Regression tests for issue #10076 -- a `virtual` / `abstract` `Current`
// PROPERTY declared on a GENERIC enumerator ancestor (`AbsG<T>`), optionally
// overridden on a generic middle class (`Mid<U>: AbsG<Pair<U>>`), read through
// a `for` loop over a source whose `GetEnumerator` returns the non-generic leaf
// (`Leaf: Mid<long>`): the element read as `0` (virtual root) or the loop was
// refused with "not yet implemented: codegen for this for statement"
// (abstract root).
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 / §12.1 / §29.2 (v0.361): a
// member declared on a generic ancestor runs at the bindings the base clauses
// fix for that ancestor, and `virtual` / `abstract` / `override` change which
// body runs, not at which bindings it runs.
//
// THE SPELLING (fix #11133, §11.2, v0.377): `IEnumerator<T>` declares
// `readonly property Current: T` (§29.1), and §11.2 (v0.377) says "a method
// `Current()` does not implement the `Current` of `IEnumerator<T>`". So the
// rows below spell `Current` as the PROPERTY the interface declares -- the
// spelling the enumerator protocol names.
//
// THE DEFECT: `possibleEnumeratorClasses` admitted a class to the checked
// enumerator set only if its `Current`'s type, read at the class's closed
// ancestor bindings, matched the element type -- and skipped that read for a
// member with a vtable slot (the slot holds the erased template). The class was
// then no candidate, and the object was driven through the erased template.
// An exact ARM never reads the slot (its callee is built at the closed
// bindings), so the arm reads the closed binding; a ROOT (reached through the
// slot) keeps the erased read.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {
void expectClean(const std::string& program, const std::string& out, bool checked = false) {
    auto r = checked ? runAotChecked(program) : runAot(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}
std::string rounds(const std::string& value) {
    std::string out;
    for (int i = 0; i < 200; ++i) out += value;
    out += '\n';
    return out;
}
const char* kMain = R"BZL(
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x.A + x.B; end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL";
const char* kSrc = R"BZL(
public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;
)BZL";
std::string absG(const std::string& currentDecl) {
    return R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  )BZL" + currentDecl + R"BZL(
end AbsG;
)BZL";
}
const char* kMidOverride = R"BZL(
public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>) base(t); end constructor;
  public override property Current: Pair<U> => _t;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<long>) base(t); end constructor;
end Leaf;
)BZL";
}  // namespace

// The issue's literal repro: virtual root `Current`, override on `Mid<U>`.
BEZEL_TEST(virtual_current_generic_ancestor_10076, virtual_root_override_on_generic_middle_200x) {
    expectClean(absG("public virtual property Current: T => _t;") + kMidOverride + kSrc + kMain,
                rounds("10000000014 "));
}

// The refusal variant: an ABSTRACT root `Current` overridden on the middle.
//
// THE ABSTRACT ROOT IS SPELLED `readonly` (§12.5): "An abstract property or
// indexer in the short form declares its accessors as an auto-property does
// (§23.1): `public abstract property Name: string;` has a `get` and a `set`,
// and `public abstract readonly property Name: string;` has only a `get`. An
// override declares the same accessors (§12.1), so `public override property
// Name: string => "circle";` overrides the `readonly` form, and is a compile
// error over the other one." The middle class's `public override property
// Current: Pair<U> => _t;` declares a `get` only, so it overrides the
// `readonly` form -- the short form without `readonly` (a `get` AND a `set`)
// would not match it.
BEZEL_TEST(virtual_current_generic_ancestor_10076, abstract_root_override_on_generic_middle_200x) {
    expectClean(absG("public abstract readonly property Current: T;") + kMidOverride + kSrc + kMain,
                rounds("10000000014 "));
}

// The same mechanism with no middle class and no override: a `virtual` root
// `Current` reached through a non-generic leaf of a closed instantiation.
BEZEL_TEST(virtual_current_generic_ancestor_10076, virtual_root_no_override_200x) {
    expectClean(absG("public virtual property Current: T => _t;") + R"BZL(
public class Leaf: AbsG<Pair<long>>
  public constructor(t: Pair<long>) base(t); end constructor;
end Leaf;
)BZL" + kSrc + kMain,
                rounds("10000000014 "));
}

// A managed (string) element: the wrong callee also mishandled the reference.
BEZEL_TEST(virtual_current_generic_ancestor_10076, string_element_virtual_root_200x) {
    expectClean(R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public virtual property Current: T => _t;
end AbsG;
public class Leaf: AbsG<string>
  public constructor(t: string) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<string>
  public virtual method GetEnumerator(): owned IEnumerator<string>
    return new Leaf("ab");
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n := "";
      for var x in d do n := n + x; end for;
      line := line + n + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL", rounds("abab "), true);
}
