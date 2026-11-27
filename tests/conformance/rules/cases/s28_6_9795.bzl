//! case: s28_6_9795
//! doc: spec
//! section: 28.6
//! title: a conditional of two plain-class call results stored into an `owned` field is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or an owned-state binding
//! cites: 28.6, 28.3.5, 20
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe r09_cond_borrow_borrow_F). Both
//!   arms are row-4 borrows, so the if-expression's meet is a borrow. Accepting twin:
//!   s28_3_5_9795 (an owned call and a `new` in the arms).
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

public class Holder
  private owned r: Widget;

  public constructor(m: Maker, c: bool)
    this.r := (if c then m.Get() else m.Alt());
  end constructor;

  public method Val(): int => this.r.N;
end Holder;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    using var h := new Holder(m, true);
    Console.WriteLine(h.Val());
    return 0;
  end Main;
end Program;
