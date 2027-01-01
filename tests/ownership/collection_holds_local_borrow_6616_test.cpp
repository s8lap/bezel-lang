// Issue #6616 — a collection that held a borrow of a binding of the method could be
// returned, or stored in a field, and read the borrowed object after its disposal.
//
// §41.1, *Storing a borrow*, clause 2: "a borrow of a scope-bound binding — an
// `owned` parameter included ... — stored into a collection that provably outlives
// that scope — the collection is a field, ... escapes the method ... — is rejected".
// *Value-copy members*: "`return local.ToArray()` over a scope-bound local [is]
// rejected".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& members, const std::string& body) {
    return R"(module M;
import System;
import System.Collections;
public class C public N: int := 5; end C;
public record W(V: C);
public class K
  public owned O: C := new C();
  public owned F: OwningArray<C> := new OwningArray<C>();
  public owned L: Array<C> := [];
  )" + members + R"(
end K;
public class Program
  public static method Main(): int
    using var c := new C();
    using var k := new K();
    k.F.Add(new C());
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

std::string made(const std::string& body, const std::string& type = "Array<C>") {
    return program("public static method Mk(c: C): owned " + type +
                       " using var d := new C(); " + body + " end Mk;",
                   "");
}

std::string stored(const std::string& body) {
    return program("public method Set() using var d := new C(); " + body +
                       " end Set;",
                   "");
}

}  // namespace

BEZEL_TEST(collection_holds_local_borrow_6616,
           collection_that_leaves_the_method_is_refused_spec_41_1) {
    const std::string dictionary = "Dictionary<int, C>";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"literal", made("return [d];")},
             {"literal in a local", made("var a: Array<C> := [c, d]; return a;")},
             {"Add", made("var a := new Array<C>(); a.Add(d); return a;")},
             {"Add of an alias",
              made("var a := new Array<C>(); var e := d; a.Add(e); return a;")},
             {"Add on one path",
              made("var a: Array<C> := [c]; if c.N > 9 then a.Add(d); end; return a;")},
             {"Add in a loop", made("var a := new Array<C>(); for var i in 0..2 do "
                                    "a.Add(d); end; return a;")},
             {"Insert", made("var a: Array<C> := [c]; a.Insert(0, d); return a;")},
             {"element store", made("var a: Array<C> := [c]; a[0] := d; return a;")},
             {"fill", made("return new Array<C>(2, d);")},
             {"Push", made("var a := new Stack<C>(); a.Push(d); return a;", "Stack<C>")},
             {"value of an entry",
              made("var a := new Dictionary<int, C>(); a[1] := d; return a;", dictionary)},
             {"Add of an entry",
              made("var a := new Dictionary<int, C>(); a.Add(1, d); return a;",
                   dictionary)},
             {"record in a literal",
              made("var a: Array<W> := [new W(d)]; return a;", "Array<W>")},
             {"record in an entry",
              made("var a := new Dictionary<int, W>(); a[1] := new W(d); return a;",
                   "Dictionary<int, W>")},
             {"ToArray", made("var a: Array<C> := [d]; return a.ToArray();")},
             {"ToArray of a query",
              made("var a: Array<C> := [d]; var b := a.Where(lambda(x) => x.N > 1)"
                   ".ToArray(); return b;")},
             {"ToArray of an owning collection",
              made("var a := new OwningArray<C>(); a.Add(new C()); return a.ToArray();")},
             {"element of an owning collection",
              made("var a := new OwningArray<C>(); a.Add(new C()); var b := new "
                   "Array<C>(); for var x in a do b.Add(x); end; return b;")},
             {"owned parameter",
              program("public static method Mk(owned d: C): owned Array<C> "
                      "var a: Array<C> := [d]; return a; end Mk;",
                      "")},
             {"field, literal in a local", stored("var a: Array<C> := [d]; L := a;")},
             {"field, Add", stored("var a := new Array<C>(); a.Add(d); L := a;")}},
            "borrow of `"),
        std::string{});
    // A closure is refused where it is stored as well (§39.1, the sink rule).
    const auto closure = bezel::test::runAot(
        made("var a: Array<() -> int> := [lambda() => d.N]; return a;",
             "Array<() -> int>"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(closure));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        closure, "returned collection holds a borrow of `d`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        closure, "closure stored in a collection (`[...]`) carries a borrow of `d`"));
}

// The collection "is a transit point, not a source" (§41.1): what it holds is judged
// by where it was borrowed from, and only while that binding still owns the value.
BEZEL_TEST(collection_holds_local_borrow_6616,
           collection_of_longer_lived_borrows_may_leave_spec_41_1) {
    const auto r = runAotChecked(program(
        R"(public method Snapshot(): owned Array<C>
    var items := F.ToArray();
    var a := new Array<C>();
    for var x in items do a.Add(x); end;
    a.Add(items[0]);
    a.Add(O);
    return a;
  end Snapshot;
  public method Adopt(): owned Array<C>
    var d := new C();
    var a: Array<C> := [d];
    F.Add(move d);
    return a;
  end Adopt;
  public static method Lengths(c: C): owned Array<int>
    using var d := new C();
    var scratch: Array<C> := [d];
    var a: Array<int> := [scratch[0].N, c.N];
    return a;
  end Lengths;
  public static method Owning(): owned OwningArray<C>
    var a := new OwningArray<C>();
    a.Add(new C());
    return a;
  end Owning;)",
        R"(using var a := k.Snapshot();
    using var b := k.Adopt();
    using var e := K.Lengths(c);
    using var f := K.Owning();
    Console.WriteLine(a.Count + b[0].N + e[0] + f[0].N);)"));
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("18\n"));
    BEZEL_EXPECT_TRUE(r.ran && r.exitCode == 0);
}
