// Regression tests for issue #10058 -- a `Current` on a GENERIC ANCESTOR
// reached through a generic middle class whose type parameter is SPELLED like
// the ancestor's (`Mid<T>: AbsG<Pair<T>>`) read as `0`.
//
// THE SPELLING (fix #11133, §11.2, v0.377): `IEnumerator<T>` declares
// `readonly property Current: T` (§29.1), and §11.2 (v0.377) says "a method
// `Current()` does not implement the `Current` of `IEnumerator<T>`". The
// class lists the head, so ONLY THE PROPERTY SPELLING IS A LEGAL PROGRAM
// here: the METHOD spelling this file used to run in two rows is REFUSED by
// §11.2. The two rows that carried the two spellings therefore became
// byte-identical, so the file keeps ONE program per shape and the row names
// say which spelling they run.
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 / §29.2 (v0.361): a member
// declared on a generic ancestor runs at the bindings the base clauses fix for
// THAT ancestor's own parameters; the middle class's `T` is a different
// parameter that merely shares a spelling.
//
// THE DEFECT: `Emitter::accessorAncestorGenericSubst` merged every ancestor
// level into one NAME-keyed map ("nearest ancestor wins"), so `Mid`'s `T :=
// long` shadowed `AbsG`'s `T := Pair<long>` and the admission test read the
// element at the wrong type. The fix reads only the declaring ancestor's
// bindings for a member declared on it.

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
std::string withMain(const std::string& decls) { return decls + kMain; }

// The ancestor's `Current` -- the PROPERTY spelling the enumerator protocol
// names (fix #11133, §11.2, v0.377: the METHOD spelling this file used to
// run in a second row is REFUSED, and its row became byte-identical to this
// one).
const char* kAbsProp = R"BZL(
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
  public property Current: T => _t;
end AbsG;
)BZL";
const char* kSrc = R"BZL(
public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;
)BZL";
const char* kMid = R"BZL(
public abstract class Mid<T>: AbsG<Pair<T>>
  public constructor(t: Pair<T>) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<long>) base(t); end constructor;
end Leaf;
)BZL";
}  // namespace

BEZEL_TEST(generic_ancestor_same_param_name_10058, property_current_mid_param_spelled_t_200x) {
    expectClean(withMain(std::string(kAbsProp) + kMid + kSrc), rounds("10000000014 "));
}

// Three levels, the SAME spelling `T` at every level (`Top<T>: Mid<Pair<T>>`
// is not used; each level wraps once): AbsG<Pair<T>> <- Mid<T>: ... <- Leaf.
BEZEL_TEST(generic_ancestor_same_param_name_10058, three_levels_same_spelling_200x) {
    expectClean(withMain(std::string(kAbsProp) + R"BZL(
public abstract class Mid0<T>: AbsG<Pair<T>>
  public constructor(t: Pair<T>) base(t); end constructor;
end Mid0;
public abstract class Mid<T>: Mid0<T>
  public constructor(t: Pair<T>) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<long>) base(t); end constructor;
end Leaf;
)BZL" + kSrc), rounds("10000000014 "));
}

BEZEL_TEST(generic_ancestor_same_param_name_10058, string_element_asan_200x) {
    expectClean(R"BZL(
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
  public property Current: T => _t;
end AbsG;
public abstract class Mid<T>: AbsG<Pair<T>>
  public constructor(t: Pair<T>) base(t); end constructor;
end Mid;
public class Leaf: Mid<string>
  public constructor(t: Pair<string>) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<Pair<string>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<string>>
    return new Leaf(new Pair<string>("mm", "nn"));
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n := "";
      for var x in d do n := n + x.A + x.B; end for;
      line := line + n + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL", rounds("mmnnmmnn "), true);
}
