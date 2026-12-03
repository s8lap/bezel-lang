//! case: s28_6_9990
//! doc: spec
//! section: 28.6
//! title: a plain (borrowing) parameter cannot be stored into an `owned` field
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or an owned-state binding
//! cites: 28.3, 28.6, 28.3.11
//! expect: reject
//! diagnostic: owned
//! notes: Harvested from the #10173 review (rev-m114, reject_borrow_param_stored_into_owned_field). The single ground is the store of the plain
//!     parameter `a` into the `owned` field; the twin is s28_3_11_9989 (the formal is `owned`).
module Conf;

public class Holder
  protected owned _a: Array<int>;
  public constructor(a: Array<int>) _a := a; end constructor;
end Holder;

public class Program
  public static method Main()
    var h := new Holder(new Array<int>(2, 500));
  end Main;
end Program;
