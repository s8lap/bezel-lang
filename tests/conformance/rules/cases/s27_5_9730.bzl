//! case: s27_5_9730
//! doc: spec
//! section: 27.5
//! title: two escaped closures share one written string cell, the writer's env outliving the reader's
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 250
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe r02_two_envs_release_a_first;
//!   calls are sequenced as statements). The reader env is released first by replacing h.a;
//!   the writer still sees the same cell.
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
      total += h.a();
      total += h.b();
      total += h.a();
      h.a := lambda() => 1;
      total += h.b();
      total += h.b();
      h.b := lambda() => 2;
      total += h.a();
      total += h.b();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
