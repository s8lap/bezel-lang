//! case: s27_5_9109
//! doc: spec
//! section: 27.5
//! title: a fresh lambda capturing a chain of capturers, stored into a field, keeps the returned closure alive
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 21395
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, probe p04_depth3_fresh_field). Trace: the
//!   stored lambda is w3() + 1 with w3() = r() + 102, so h.F() = n+104 = 105 at n = 1; 500 + 199*105 = 21395.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var w2 := lambda() => w() + 1;
    var w3 := lambda() => w2() + 1;
    if n = 1 then
      h.F := lambda() => w3() + 1;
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
