//! case: s28_6_9553
//! doc: spec
//! section: 28.6
//! title: an `OwningArray<T>.First()` borrow stored into an `owned` field is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection
//!   slot, or an owned-state binding
//! cites: 28.3.4, 28.3.5, 2.16
//! expect: reject
//! diagnostic: borrow
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe u6_first). First() returns a
//!   plain class T, a borrow with the receiver as source (28.3.5 row 4); storing it at an
//!   `owned` field is the 28.6 error. The twin takes an owned copy with Dup().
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
    using var xs := new OwningArray<Widget>();
    xs.Add(new Widget());
    r := xs.First();
  end Run;
end Holder;
