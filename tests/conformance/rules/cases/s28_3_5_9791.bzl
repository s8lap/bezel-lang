//! case: s28_3_5_9791
//! doc: spec
//! section: 28.3.5
//! title: an `owned`-returning interface call stored into an `owned` field is accepted
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.6
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe a05_owned_interface_F). Accepting
//!   twin of s28_6_9791: the declared return is `owned`, so the call is an owned production (row
//!   1) and 28.6 admits it into an owned field. Base-green admit row.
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
    this.r := m.Make();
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
