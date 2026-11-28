//! case: s28_6_9551
//! doc: spec
//! section: 28.6
//! title: a `Shared<T>.Get()` borrow stored into an `owned` field through `this` is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection
//!   slot, or an owned-state binding
//! cites: 28.3.4, 28.3.5, 2.16
//! expect: reject
//! diagnostic: borrow
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe u5_this_method). The same
//!   borrow as the plain `r := sh.Get()` spelling, stored through `this.` (the issue's repro
//!   is the plain spelling, see the next case).
module Conf;

public class Widget
  public N: int;

  public constructor()
    N := 7;
  end constructor;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Dup(): owned Widget => new Widget(N);
end Widget;

public class Holder
  private owned r: Widget? := null;

  public constructor()
  end constructor;

  public method Run()
    using var sh := new Shared<Widget>(new Widget());
    this.r := sh.Get();
  end Run;
end Holder;
