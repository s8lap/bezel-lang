//! case: s27_5_9111
//! doc: spec
//! section: 27.5
//! title: an alias of a capturer formed in a do block and stored in a field keeps the returned closure alive
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1296
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, probe p20_do_scope_alias_stored). Trace: the
//!   stored alias a is q, q() = r() + 2 = 4 at n = 1; 500 + 199*4 = 1296. The capture sits one scope deeper
//!   than the declaration of r.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    do
      var q := lambda() => r() + 2;
      var a := q;
      if n = 1 then
        h.F := a;
      end if;
    end;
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
