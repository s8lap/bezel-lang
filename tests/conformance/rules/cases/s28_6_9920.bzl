//! case: s28_6_9920
//! doc: spec
//! section: 28.6
//! title: a static owned readonly field's declaration initializer holding a static-property borrow is
//!   rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe r08_static_owned_borrow). The
//!   static owned field is an owned location disposed at program exit (22.13); a borrow of S.s would be
//!   disposed a second time. Accepting twin: s28_6_9921.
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
  private static owned readonly r: Widget := S.P;
end Holder;
public class Program
  public static method Main()
    using var h := new Holder();
  end Main;
end Program;
