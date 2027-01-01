// Issue #8309 — `ToSet()` over strings built a set that held no reference to its elements,
// while the disposal of a `Set<string>` gives one back for each. The disposal aborted
// ("refcount over-release (string)") or freed strings that the source still used.
//
// §41.1 (v0.390): a string element is a runtime-managed reference that the slot shares
// (§37.8). stdlib §5: `ToSet(): owned Set<T>`.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::AcceptedProgram;
using bezel::test::wrongRuns;

namespace {

// Runs `body` 50 times with the array `xs` of the strings "a", "b", "a" and the number of
// the run. `n` is 0 only in the first run, which prints.
std::string program(const std::string& body, const std::string& call = "Go(i);") {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Bag: IEnumerable<string>
  private owned items: Array<string>;
  public constructor(n: int) this.items := Program.Strings(n); end constructor;
  public method GetEnumerator(): IEnumerator<string>
    for var s in this.items do yield return s; end;
  end GetEnumerator;
end Bag;
public class Holder
  public owned f: Set<string>;
  public constructor(xs: Array<string>) this.f := xs.ToSet(); end constructor;
end Holder;
public class Program
  public static method Strings(n: int): owned Array<string>
    var a := new Array<string>();
    a.Add("a" + n.ToString()); a.Add("b" + n.ToString()); a.Add("a" + n.ToString());
    return a;
  end Strings;
  static method Say(n: int, o: Object) if n = 0 then Console.WriteLine(o); end; end Say;
  static method Show(n: int, s: Set<string>)
    Say(n, s.Count.ToString() + s.Contains("a" + n.ToString()).ToString());
  end Show;
  static method Take(n: int, owned s: Set<string>) Show(n, s); end Take;
  static method Make(n: int): owned Set<string>
    using var a := Strings(n); return a.ToSet();
  end Make;
  static method Of<T>(a: Array<T>): owned Set<T> where T: hashable => a.ToSet();
  static method Count<T>(a: Array<T>): int where T: hashable
    using var s := a.ToSet(); return s.Count;
  end Count;
  static method Merge<T>(a: Array<T>, b: Array<T>): int where T: hashable
    using var s := new Set<T>(); s.UnionWith(a); s.Remove(b[0]); s.UnionWith(b);
    s.IntersectWith(a); return s.Count;
  end Merge;
  static method Lazy(n: int): IEnumerable<string>
    yield return "a" + n.ToString(); yield return "a" + n.ToString();
  end Lazy;
  static async method Later(n: int): Task
    using var xs := Strings(n); using var s := xs.ToSet(); await Task.Delay(0); Show(n, s);
  end Later;
  static method Go(n: int) using var xs := Strings(n); )" +
           body + R"( Say(n, xs[0] + xs[1] + xs[2]); end Go;
  public static async method Main(): Task<int>
    var i := 0;
    while i < 50 do )" +
           call + R"( i := i + 1; end;
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(to_set_string_elements_8309, the_set_holds_its_strings_spec_41_1) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"using var", program("using var s := xs.ToSet(); Show(n, s);"), "2True\na0b0a0\n"},
            {"returned", program("using var s := Make(n); Show(n, s);"), "2True\na0b0a0\n"},
            {"owned field",
             program("using var h := new Holder(xs); h.f := xs.ToSet(); Show(n, h.f);"),
             "2True\na0b0a0\n"},
            {"owned parameter", program("Take(n, xs.ToSet());"), "2True\na0b0a0\n"},
            {"in a collection",
             program("using var l := new OwningArray<Set<string>>(); l.Add(xs.ToSet()); "
                     "Show(n, l[0]);"),
             "2True\na0b0a0\n"},
            {"async method", program("", "await Later(i);"), "2True\n"},
            {"from a generic method", program("using var s := Of<string>(xs); Show(n, s);"),
             "2True\na0b0a0\n"},
            {"changed",
             program("using var s := xs.ToSet(); s.Add(\"c\"); s.Remove(\"b\" + n.ToString()); "
                     "Show(n, s); s.Clear();"),
             "2True\na0b0a0\n"},
            {"outlives its source",
             program("var t := Strings(n); using var s := t.ToSet(); t.Dispose(); Show(n, s);"),
             "2True\na0b0a0\n"},
            {"nullable elements",
             program("using var a := new Array<string?>(); a.Add(xs[0]); a.Add(null); "
                     "a.Add(xs[2]); using var s := a.ToSet(); Say(n, s.Count);"),
             "2\na0b0a0\n"},
        }),
        "");
}

BEZEL_TEST(to_set_string_elements_8309, every_source_spec_41_1) {
    const auto of = [](const std::string& source) {
        return program("using var ys := Strings(n + 1); using var b := new Bag(n); "
                       "using var t := new Set<string>(); t.Add(xs[0]); using var s := " +
                       source + ".ToSet(); Show(n, s);");
    };
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"where", of("xs.Where(lambda(x: string) => x.Length > 1)"), "2True\na0b0a0\n"},
            {"distinct", of("xs.Distinct()"), "2True\na0b0a0\n"},
            {"union", of("xs.Union(ys)"), "4True\na0b0a0\n"},
            {"intersect", of("xs.Intersect(t)"), "1True\na0b0a0\n"},
            {"except", of("xs.Except(ys)"), "2True\na0b0a0\n"},
            {"a set", of("t"), "1True\na0b0a0\n"},
            {"a user class", of("b"), "2True\na0b0a0\n"},
            {"an iterator", of("Lazy(n)"), "1True\na0b0a0\n"},
            {"an iterator's query", of("Lazy(n).Where(lambda(x: string) => x.Length > 1)"),
             "1True\na0b0a0\n"},
            {"a fresh array", of("xs.ToArray()"), "2True\na0b0a0\n"},
            {"a fresh set", of("Make(n)"), "2True\na0b0a0\n"},
            {"a union with a fresh set", of("xs.Union(Make(n + 1))"), "4True\na0b0a0\n"},
            {"a union with a fresh array", of("t.Union(Strings(n + 1))"), "3True\na0b0a0\n"},
            {"a flattened query", of("t.SelectMany(lambda(x: string) => xs).Distinct()"),
             "2True\na0b0a0\n"},
        }),
        "");
}

// stdlib §4.10: the members that take elements from another collection.
BEZEL_TEST(to_set_string_elements_8309, set_algebra_spec_41_1) {
    const auto on = [](const std::string& change) {
        return program("using var ys := Strings(n + 1); ys.Add(xs[0]); "
                       "using var s := new Set<string>(); " + change + " Show(n, s);");
    };
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"union", on("s.UnionWith(xs); s.UnionWith(ys);"), "4True\na0b0a0\n"},
            {"intersection", on("s.UnionWith(xs); s.IntersectWith(ys);"), "1True\na0b0a0\n"},
            {"difference", on("s.UnionWith(ys); s.ExceptWith(Strings(n + 1));"),
             "1True\na0b0a0\n"},
            {"with a fresh set", on("s.UnionWith(Make(n)); s.UnionWith(xs.ToSet());"),
             "2True\na0b0a0\n"},
            {"in a generic method", program("using var ys := Strings(n); "
                                            "Say(n, Merge<string>(xs, ys));"),
             "2\na0b0a0\n"},
        }),
        "");
}

BEZEL_TEST(to_set_string_elements_8309, a_set_without_an_owner_spec_37_3) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"local", program("var s := xs.ToSet(); Show(n, s);"), "2True\na0b0a0\n"},
            {"receiver", program("Say(n, xs.ToSet().Count);"), "2\na0b0a0\n"},
            {"argument", program("Show(n, xs.ToSet());"), "2True\na0b0a0\n"},
            {"loop", program("for var x in xs.ToSet() do Say(n, x); end;"), "a0\nb0\na0b0a0\n"},
            {"in a generic method", program("Say(n, Count<string>(xs) + Of<string>(xs).Count);"),
             "4\na0b0a0\n"},
        }),
        "");
}
