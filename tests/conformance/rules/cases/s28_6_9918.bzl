//! case: s28_6_9918
//! doc: spec
//! section: 28.6
//! title: a nullable owned field's declaration initializer holding a static-property borrow is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe r11_nullable_borrow). The nullable
//!   slot `Widget?` is still an owned location; null is admitted there, a borrow is not. Accepting
//!   twin: s28_6_9919 (null).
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
  private owned r: Widget? := S.P;
end Holder;
public class Program
  public static method Main()
    using var h := new Holder();
  end Main;
end Program;
