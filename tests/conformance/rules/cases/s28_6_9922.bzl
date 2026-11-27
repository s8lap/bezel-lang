//! case: s28_6_9922
//! doc: spec
//! section: 28.6
//! title: a static field read in an owned field initializer is rejected despite another class's owned
//!   param
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe b04). The owned-parameter allowance
//!   is per class: class A's `owned w` does not make a static field `w` of Holder an owned source.
//!   Accepting twin: s28_6_9913.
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
public class A(owned w: Widget)
  private owned q: Widget := w;
end A;
public class Holder
  private static readonly w: Widget := new Widget();
  private owned r: Widget := w;
end Holder;
public class Program
  public static method Main()
    using var h := new Holder();
  end Main;
end Program;
