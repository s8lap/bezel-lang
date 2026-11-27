//! case: s28_3_9902
//! doc: spec
//! section: 28.3
//! title: a lambda in a while condition with a break runs every pass's condition from scratch
//! rule: Conditions and guards are per-evaluation boundaries: temporaries never accumulate across iterations.
//! cites: 28.3, 27.3
//! expect: run
//! stdout: 199
//! notes: Harvested from the #9530 review (r43-rev-c119-9530-ff2, x_lam_in_while). The condition holds a lambda
//!   whose body builds a temporary, and a second temporary after `and`. Trace: both operands are true on
//!   every evaluation (the strings "p1000"... and "q1000"... have positive length). The body increments `i`
//!   and breaks when `i` reaches 200, before incrementing `t`; so `t` is incremented for i = 1..199 only:
//!   199.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  public static method Apply(f: (int) -> int, k: int): int => f(k);

  public static method Main()
    var t := 0;
    var i := 0;
    while Program.Apply(lambda(k: int) => (if Shape.Named("p" + k.ToString()).Size() > 0 then 1 else 0), i + 1000) > 0 and Shape.Named("q" + (i + 1000).ToString()).Size() > 0 do
      i := i + 1;
      if i >= 200 then break; end;
      t := t + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
