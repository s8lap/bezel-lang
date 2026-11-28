//! case: s28_3_3_9572
//! doc: spec
//! section: 28.3.3
//! title: an owned local reassigned from the first element of an owning array is rejected
//! rule: an **owned-state** LHS requires an owned RHS — a fresh producer, or a named owned
//!   binding under the explicit transfer marker (`x := move y;`)
//! cites: 28.3.5
//! expect: reject
//! diagnostic: state match on reassignment
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe n12). The right-hand side is
//!   a borrow (`oa.First()` at a class element type, which returns a borrow sourced from the
//!   receiver (stdlib 5)) stored into an owned-state local, so the store would make the
//!   local dispose a value it does not own. Exactly one error site; the accepting twin (the
//!   RHS replaced by an owned producer, `.Dup()`) compiles.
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
  public static method Demo(k: int): int
    using var sh := new Shared<Widget>(new Widget(5));
    using var src := new Src();
    using var oa := new OwningArray<Widget>();
    oa.Add(new Widget(2));
    var x := new Widget(1);
    x := oa.First();
    return x.N;
  end Demo;

  public static method Main()
    Console.WriteLine(Program.Demo(1));
  end Main;
end Program;
