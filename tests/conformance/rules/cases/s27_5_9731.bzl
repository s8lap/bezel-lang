//! case: s27_5_9731
//! doc: spec
//! section: 27.5
//! title: two escaped closures share one written string cell, the writer's env released first
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 190
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe r03_two_envs_release_b_first;
//!   calls are sequenced as statements).
module Conf;

public class Holder
  public a: () -> int := lambda() => 0;
  public b: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Make(h: Holder, n: int)
    var s := "a" + n.ToString();
    h.a := lambda() => s.Length;
    h.b := lambda() => do s := s + "x"; return s.Length; end;
    s := "bb" + n.ToString();
  end Make;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      Program.Make(h, i);
      total += h.b();
      total += h.a();
      h.b := lambda() => 2;
      total += h.a();
      total += h.a();
      h.a := lambda() => 1;
      total += h.a();
      total += h.b();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
