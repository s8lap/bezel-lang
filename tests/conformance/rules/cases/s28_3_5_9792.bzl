//! case: s28_3_5_9792
//! doc: spec
//! section: 28.3.5
//! title: an `owned`-returning extension call stored into an `owned` field is accepted
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.6
//! expect: run
//! stdout: 100
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe a04_owned_extension_F). Accepting
//!   twin of s28_6_9792: the declared return is `owned`, so the call is an owned production (row
//!   1) and 28.6 admits it into an owned field. Base-green admit row.
module Conf;

public class Widget
  public N: int;

  public constructor(n: int)
    this.N := n;
  end constructor;
end Widget;

public class Maker
  private owned w: Widget;

  public constructor(n: int)
    this.w := new Widget(n);
  end constructor;

  public method Get(): Widget => this.w;

  public method Alt(): Widget => this.w;

  public method Make(): owned Widget => new Widget(this.w.N + 1);
end Maker;

public extension Maker
  public method Peek(): Widget => this.Get();

  public method Fresh(): owned Widget => new Widget(100);
end extension;

public class Holder
  private owned r: Widget;

  public constructor(m: Maker)
    this.r := m.Fresh();
  end constructor;

  public method Val(): int => this.r.N;
end Holder;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    using var h := new Holder(m);
    Console.WriteLine(h.Val());
    return 0;
  end Main;
end Program;
