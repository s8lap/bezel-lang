//! case: s28_6_9550
//! doc: spec
//! section: 28.6
//! title: a `Shared<T>.Get()` borrow stored into an `owned` field through a null-conditional call
//!   is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection
//!   slot, or an owned-state binding
//! cites: 28.3.4, 28.3.5, 2.16
//! expect: reject
//! diagnostic: borrow
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe r9_nullcond_get).
//!   Shared<T>.Get() is declared `Get(): T`, a plain class return, so its result is a borrow
//!   (28.3.5 row 4: instance callee, source the receiver); the `?.` form is the same call.
//!   The twin stores an owned clone instead.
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
    var q: Shared<Widget>? := sh;
    r := q?.Get();
  end Run;
end Holder;
