// Issue #11203 — `Take(h?.F)` at an `owned` parameter was accepted, so the callee
// freed a value that `h` frees again. A cast (#10954) and an arm that names an
// owned local hid the borrow at the same position.
//
// §36.4 classifies an expression by its form: a field read is "Borrowed
// (source: `obj`)" and `?.` does not change that (§7.5), `x as T` is "Borrowed"
// even over an owned `x`, and an unmarked read of an owned binding "remains a
// borrow arm". §38.2: a value at an `owned` parameter is handed over.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

// `call` runs with an owned `k: K?`, `s: J` and a condition `c` in scope.
std::string program(const std::string& call) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class J: I
end J;
public record R(V: Object);
public class K
  public owned F: J := new J();
  public method Get(): J => this.F;
end K;
public class T
  public constructor(owned i: I?)
    if i is not null then i.Dispose(); end;
  end constructor;
end T;
public choice OC
  One(owned v: I?), Nil;
end OC;
public class Program
  static method Take(owned i: I?)
    if i is not null then i.Dispose(); end;
  end Take;
  static method Work(c: bool)
    var k: K? := new K();
    using var s := new J();
    var r := new R(s);
)" + call + R"(
  end Work;
  public static method Main(): int
    Program.Work(true);
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(owned_argument_proven_borrow_11203,
           proven_borrow_is_refused_at_an_owned_argument_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`?.` read", program("Take(k?.F);")},
             {"`?.` read under `!`", program("Take((k?.F)!);")},
             {"cast of an owned local", program("Take(s as I);")},
             {"cast under `!`", program("Take((s as I)!);")},
             {"cast of an `Object` component", program("Take(r.V as I);")},
             {"`if` with an owned local as an arm",
              program("Take((if c then k!.F else s));")},
             {"`case` with an owned local as an arm",
              program("Take((case c of true => k!.F, _ => s));")},
             {"constructor", program("using var t := new T(k?.F);")},
             {"choice payload", program("using var o := OC.One(s as I);")},
             {"`Add`", program("using var q := new OwningArray<I?>(); "
                               "q.Add(k?.F);")},
             {"slot store", program("using var q := new OwningArray<I?>(); "
                                    "q.Add(new I()); q[0] := s as I;")},
             {"slot `??=`", program("using var q := new OwningArray<I?>(); "
                                    "q.Add(null); q[0] ??= s as I;")}},
            "a borrow cannot be passed where an `owned` value is required"),
        std::string());
}
