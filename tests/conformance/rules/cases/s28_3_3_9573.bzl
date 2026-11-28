//! case: s28_3_3_9573
//! doc: spec
//! section: 28.3.3
//! title: locals inside a lambda body are state-matched like locals of a method
//! rule: a **borrowed-state** LHS requires a borrow (or `null`) RHS
//! cites: 28.3.1
//! expect: run
//! stdout: 10
//! issue: 9762
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe n16). Hand trace: k = 1: lb
//!   is a borrow of src (7); lx takes src.Make() (3) and then lx.Self().Dup(), an owned copy
//!   of 3: 3 + 7 = 10.
module Conf;

public class Widget
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
  public static method Make(n: int): owned Widget => new Widget(n);
  public method Self(): Widget => this;
  public method Dup(): owned Widget => new Widget(N);
end Widget;

public class Src
  private owned w: Widget;
  public constructor()
    w := new Widget(7);
  end constructor;
  public method Get(): Widget => w;
  public method Make(): owned Widget => new Widget(3);
end Src;

public class Box<T> where T: class
  private owned v: T;
  public constructor(owned t: T)
    v := t;
  end constructor;
  public method Get(): T => v;
end Box;

public class Program
  public static method Run(k: int): int
    using var sh := new Shared<Widget>(new Widget(5));
    using var src := new Src();
    var f := lambda(): int =>
      do
        var lb := sh.Get();
        lb := src.Get();
        var lx := new Widget(1);
        lx := (case k of 1 => src.Make(), _ => sh.Get().Dup());
        lx := lx.Self().Dup();
        return lx.N + lb.N;
      end;
    return f();
  end Run;

  public static method Main()
    Console.WriteLine(Program.Run(1));
  end Main;
end Program;
