//! case: s28_6_9570
//! doc: spec
//! section: 28.6
//! title: a borrow stored into an owning-dictionary slot is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection
//!   slot, or an owned-state binding
//! cites: 28.3.3
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe n06). The right-hand side is
//!   a borrow (`sh.Get()` stored through the indexer of an `OwningDictionary<int, Widget>`)
//!   stored into an owned-state local, so the store would make the local dispose a value it
//!   does not own. Exactly one error site; the accepting twin (the RHS replaced by an owned
//!   producer, `.Dup()`) compiles.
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
    using var od := new OwningDictionary<int, Widget>();
    od.Add(1, new Widget(2));
    od[1] := sh.Get();
    return od[1].N;
  end Demo;

  public static method Main()
    Console.WriteLine(Program.Demo(1));
  end Main;
end Program;
