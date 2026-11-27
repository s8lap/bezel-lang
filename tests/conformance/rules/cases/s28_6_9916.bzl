//! case: s28_6_9916
//! doc: spec
//! section: 28.6
//! title: an owned field's declaration initializer holding a null-coalescing of two borrows is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe r05_coalesce). `S.t ?? S.P`: both
//!   operands are borrows, so the join is a borrow (28.3.4 a ?? b row, borrowed meet borrowed =
//!   borrowed). Accepting twin: s28_6_9912.
module Conf;

public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class S
  private static readonly s: Widget := new Widget();
  private static readonly s2: Widget := new Widget();
  public static readonly t: Widget? := null;
  public static property P: Widget => s;
  public static property P2: Widget => s2;
  public static method Make(): owned Widget
    return new Widget();
  end Make;
end S;
public class Holder
  private owned r: Widget := S.t ?? S.P;
end Holder;
public class Program
  public static method Main()
    using var h := new Holder();
  end Main;
end Program;
