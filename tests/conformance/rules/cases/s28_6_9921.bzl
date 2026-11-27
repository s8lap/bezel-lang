//! case: s28_6_9921
//! doc: spec
//! section: 28.6
//! title: a static owned readonly field's declaration initializer holding a fresh producer is admitted
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe a06_staticowned_new). Accepting
//!   twin of s28_6_9920.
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
  private static owned readonly r: Widget := new Widget();
end Holder;
public class Program
  public static method Main(): int
    var i := 0;
    while i < 100 do
      using var h := new Holder();
      i := i + 1;
    end while;
    Console.WriteLine(S.P.N);
    return 0;
  end Main;
end Program;
