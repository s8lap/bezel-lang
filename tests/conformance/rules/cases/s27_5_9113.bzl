//! case: s27_5_9113
//! doc: spec
//! section: 27.5
//! title: a lambda body returning its own closure local by name keeps it alive while an alias is stored
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1893
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, probe
//!   p23_lambda_body_returns_local_alias_stored). Trace: mk() builds r2() = n+5 and w5() = r2() + 1 and
//!   returns r2 by name; at n = 1 the alias of w5 is stored in h.F, whose value is 7; g() = n+5 is never 0.
//!   500 + 199*7 = 1893.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var mk := lambda(): () -> int => do
      var r2 := lambda() => n + 5;
      var w5 := lambda() => r2() + 1;
      var a := w5;
      if n = 1 then
        h.F := a;
      end if;
      return r2;
    end;
    var g := mk();
    var x := g();
    if x = 0 then
      h.F := lambda() => 5;
    end if;
    return r;
  end Use;

  public static method Main()
    var total := 0;
    using var h := new Holder();
    for var j in 0 ..< 200 do
      var f := Program.Use(j mod 4, h);
      total := total + f() + h.F();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
