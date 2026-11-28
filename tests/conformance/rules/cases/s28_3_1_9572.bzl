//! case: s28_3_1_9572
//! doc: spec
//! section: 28.3.1
//! title: a case expression over owned producers feeds an owned local and an owning-array slot
//! rule: owned ⊓ owned = owned, obligation carried forward
//! cites: 28.6
//! expect: run
//! output: 12
//!   8
//!   10
//! issue: 9762
//! notes: Harvested from the #9762 review (r43-rev-c203-9762, probe n13). Hand trace: src.Make()
//!   is 3, sh.Get().Dup() is 5. k = 1: slot 3, x = 9: 12. k = 2: slot 5, x = 3: 8. k = 3:
//!   slot 5, x = 5: 10.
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
    using var oa := new OwningArray<Widget>();
    oa.Add(new Widget(2));
    oa[0] := (case k of 1 => src.Make(), _ => sh.Get().Dup());
    var x := new Widget(1);
    x := (case k of 1 => new Widget(9), 2 => src.Make(), _ => sh.Get().Dup());
    return x.N + oa[0].N;
  end Run;

  public static method Main()
    Console.WriteLine(Program.Run(1));
    Console.WriteLine(Program.Run(2));
    Console.WriteLine(Program.Run(3));
  end Main;
end Program;
