//! case: s28_3_3_9574
//! doc: spec
//! section: 28.3.3
//! title: an owned local reassigned from a static factory, an owned if expression and a move is
//!   admitted
//! rule: an **owned-state** LHS requires an owned RHS — a fresh producer, or a named owned
//!   binding under the explicit transfer marker (`x := move y;`)
//! cites: 28.3.5
//! expect: run
//! stdout: 239
//! issue: 9762
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe r1). Hand trace: x is 2 after
//!   the factory, 3 after the if (k = 1, src.Make()), 9 after the move: c = 2, 23, 239.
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
    var x := new Widget(1);
    x := Widget.Make(2);
    var c := x.N;
    x := (if k = 1 then src.Make() else new Widget(4));
    c := c * 10 + x.N;
    var y := new Widget(9);
    x := move y;
    c := c * 10 + x.N;
    return c;
  end Run;

  public static method Main()
    Console.WriteLine(Program.Run(1));
  end Main;
end Program;
