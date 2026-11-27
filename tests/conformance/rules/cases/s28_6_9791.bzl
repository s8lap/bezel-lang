//! case: s28_6_9791
//! doc: spec
//! section: 28.6
//! title: an interface-declared plain return stored into an `owned` field is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or an owned-state binding
//! cites: 28.6, 28.3.5
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe r02_interface_plain_F). The call
//!   is made through IMaker, whose Get() declares a plain `Widget` return; a member classifies at
//!   the declaration it implements (28.3.5 Inheritance). Accepting twin: s28_3_5_9791.
module Conf;

public class Widget
  public N: int;

  public constructor(n: int)
    this.N := n;
  end constructor;
end Widget;

public interface IMaker
  method Get(): Widget;
  method Make(): owned Widget;
end IMaker;

public class Maker: IMaker
  private owned w: Widget;

  public constructor(n: int)
    this.w := new Widget(n);
  end constructor;

  public method Get(): Widget => this.w;

  public method Alt(): Widget => this.w;

  public method Make(): owned Widget => new Widget(this.w.N + 1);
end Maker;

public class Holder
  private owned r: Widget;

  public constructor(m: IMaker)
    this.r := m.Get();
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
