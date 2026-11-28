//! case: s28_3_5_9572
//! doc: spec
//! section: 28.3.5
//! title: a function value with an owned return, invoked into an owned local, is an owned
//!   producer
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.3
//! expect: run
//! stdout: 44
//! issue: 9762
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe n18). Hand trace: g() yields
//!   a fresh Widget(4) both times (row 1: owned); k = 1 takes the g() arm: 4 * 10 + 4 = 44.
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
    var g: () -> owned Widget := lambda() => new Widget(4);
    var x := new Widget(1);
    x := g();
    var a := x.N;
    x := (case k of 1 => g(), _ => null)!;
    return a * 10 + x.N;
  end Run;

  public static method Main()
    Console.WriteLine(Program.Run(1));
  end Main;
end Program;
