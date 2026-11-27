//! case: s28_6_9919
//! doc: spec
//! section: 28.6
//! title: a nullable owned field's declaration initializer holding null is admitted
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.5, 28.3.4
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9395 review (r43-rev-m228-9395, probe a05_null). Accepting twin of
//!   s28_6_9918: null carries no ownership, so 28.6's borrow rule does not apply.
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
  private owned r: Widget? := null;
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
