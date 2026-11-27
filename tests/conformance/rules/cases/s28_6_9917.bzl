//! case: s28_6_9917
//! doc: spec
//! section: 28.6
//! title: an owned field's declaration initializer choosing between two borrows is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe r10_cond_both_borrow; its second
//!   arm S.src.w is replaced by a second static property). Both arms of the if-expression are borrows,
//!   so the meet is a borrow (28.3.4 if-expression row, borrowed meet borrowed = borrowed). Accepting
//!   twin: s28_6_9912.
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
  private owned r: Widget := (if true then S.P else S.P2);
end Holder;
public class Program
  public static method Main()
    using var h := new Holder();
  end Main;
end Program;
