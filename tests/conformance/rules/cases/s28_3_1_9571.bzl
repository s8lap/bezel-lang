//! case: s28_3_1_9571
//! doc: spec
//! section: 28.3.1
//! title: a borrowed local reassigned from a case or if expression of borrows stays a borrow
//! rule: borrowed ⊓ borrowed = borrowed, carrying the union of the arms' source sets (K2.2);
//! cites: 28.3.3
//! expect: run
//! output: 57
//!   75
//! issue: 9762
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe n04). Hand trace: sh holds 5
//!   and src holds 7. k = 1: the case yields sh (5) and the if yields src (7): 5 * 10 + 7 =
//!   57. k = 2: the case yields src (7), the if yields sh (5): 75.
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
    var b := sh.Get();
    b := (case k of 1 => sh.Get(), _ => src.Get());
    var r := b.N;
    b := (if k = 1 then src.Get() else sh.Get());
    return r * 10 + b.N;
  end Run;

  public static method Main()
    Console.WriteLine(Program.Run(1));
    Console.WriteLine(Program.Run(2));
  end Main;
end Program;
