// Issue #7436 — `F.Dispose(); use(F.N);` was accepted, and the read reached a dead object.
//
// §39.3 *Use after a dominating field write*: a use of a local that borrows the field is an
// error there, "and so is a read of `r.f` itself after an explicit `r.f.Dispose()` or
// `r.f.DisposeAsync()` that dominates it in the same window".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;
public class H
  private owned F: R := new R(1);
  private owned Q: R? := new R(2);
  private K: int := 0;
  public property Ren: int get => 1; set => do F := new R(value); end; end Ren;
  public method Fill(): int F := new R(5); return 1; end Fill;
  public method Go(c: bool): int
    )" + body + R"(
    return K;
  end Go;
end H;
public class Filler
  private _h: H;
  public constructor(h: H) _h := h; end constructor;
  destructor _ := _h.Fill(); end destructor;
end Filler;
public class Program
  public static method Main(): int
    using var h := new H();
    return h.Go(true);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(read_of_disposed_field_7436, dominated_read_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"implicit this", program("F.Dispose(); K := F.N;")},
                    {"written this", program("this.F.Dispose(); K := F.N;")},
                    {"nullable", program("Q!.Dispose(); K := Q!.N;")},
                    {"argument", program("F.Dispose(); Console.WriteLine(F.N);")},
                    {"after an inert store", program("F.Dispose(); K := 3; K := this.F.N;")},
                    {"in a branch", program("F.Dispose(); if c then K := F.N; end;")},
                    {"after a second disposal", program("F.Dispose(); F.Dispose(); K := F.N;")},
                    {"after `?.Dispose()` of the same field",
                     program("Q!.Dispose(); Q?.Dispose(); K := Q!.N;")},
                    {"after the scope of a number",
                     program("F.Dispose(); do var k: int; k := 1; K := k; end; K := F.N;")},
                    {"in an atom that runs nothing",
                     program("F.Dispose(); K := (var t := 1; F.N + t);")}},
                   "after the explicit disposal of"),
        std::string{});
}

// "in the same window": a write that the walk may not see ends it, by a setter, a call
// inside a binding atom, or the destructor of a local whose scope ends.
BEZEL_TEST(read_of_disposed_field_7436, field_written_in_between_is_kept_spec_39_3) {
    const std::string print = " Console.WriteLine(F.N); K := 0;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"setter", program("F.Dispose(); Ren := 5;" + print), "5\n"},
                   {"compound setter", program("F.Dispose(); Ren++;" + print), "2\n"},
                   {"binding atom", program("F.Dispose(); K := (var z := Fill(); F.N + z); "
                                            "Console.WriteLine(K); K := 0;"), "6\n"},
                   {"local without an initializer",
                    program("do var t: Filler; t := new Filler(this); F.Dispose(); end;" + print),
                    "5\n"},
                   {"local of type `Object` that held a number",
                    program("do var t: Object := 1; t := new Filler(this); F.Dispose(); end;" +
                            print),
                    "5\n"},
                   {"null-conditional disposal",
                    program("Q!.Dispose(); Q?.Dispose(); Q := new R(3); Console.WriteLine(Q!.N);"),
                    "3\n"}}),
        std::string{});
}

// Issue #11630 — `F?.Dispose()`, a disposal on each path and `??=` were no disposal and no
// read. §39.3, v0.388: "Each path may meet a disposal of its own"; "Any of K3.9's spellings
// counts"; "and so is `r.f ??= e;`, which reads the field first".
BEZEL_TEST(read_of_disposed_field_7436, every_path_disposed_the_field_11630_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"null test after `?.`", program("Q?.Dispose(); if Q = null then K := 1; end;")},
             {"written this", program("this.Q?.Dispose(); if this.Q is null then K := 1; end;")},
             {"both arms", program("if c then Q!.Dispose(); else Q?.Dispose(); end; K := Q!.N;")},
             {"`elif`", program("if c then F.Dispose(); elif K = 2 then F.Dispose(); "
                                "else F.Dispose(); end; K := F.N;")},
             {"arms of a `case`",
              program("case K of 1 => F.Dispose(), _ => F.Dispose() end; K := F.N;")},
             {"block arms of a `case`", program("case c of true => do F.Dispose(); end, "
                                                "false => do F.Dispose(); end end; K := F.N;")},
             {"body and `catch`", program("try F.Dispose(); catch var e: Exception => "
                                          "F.Dispose(); end try; K := F.N;")},
             {"other arm leaves", program("if c then Q?.Dispose(); else return 3; end; K := Q!.N;")},
             {"coalescing store", program("Q!.Dispose(); Q ?" "?= new R(4);")},
             {"coalescing store after `?.`", program("Q?.Dispose(); this.Q ?" "?= new R(4);")},
             {"in the lambda that disposes",
              program("var f := lambda(): int => do Q?.Dispose(); return Q!.N; end; K := f();")},
             {"a borrow taken before `?.`", program("var b := Q; Q?.Dispose(); K := b!.N;")}},
            "after the explicit disposal of"),
        std::string{});
}

// Issue #11630 — the null test that stays legal printed `True`. §39.3, v0.388: "The disposal
// does not empty the field", in a lambda body as after a disposal on some paths only.
BEZEL_TEST(read_of_disposed_field_7436, disposal_keeps_the_field_11630_spec_37_1_39_3) {
    const std::string print = " Console.WriteLine(Q = null); K := 0;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"lambda body",
                    program("Q!.Dispose(); var f := lambda(): bool => Q = null; "
                            "Console.WriteLine(f()); K := 0;"), "False\n"},
                   {"one arm", program("if c then Q?.Dispose(); end;" + print), "False\n"},
                   {"disposed twice, then replaced, fifty times",
                    program("for var i in 0..<50 do if c then Q?.Dispose(); end; Q?.Dispose(); "
                            "Q := new R(i); if c then Q!.Dispose(); end; end;" + print),
                    "False\n"},
                   {"taken out", program("if c then Q?.Dispose(); end; var o := move Q; "
                                         "Console.WriteLine(o = null); K := 0;"), "False\n"}}),
        std::string{});
}
