//! case: s28_3_5_9554
//! doc: spec
//! section: 28.3.5
//! title: a result the callee declares `owned` is stored into an `owned` field after a
//!   `Shared<T>.Get()`
//! rule: `owned T` over a non-mint-announcing type
//! cites: 28.3.4, 28.6
//! expect: run
//! stdout: 7
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe a1_dup_stored). Dup() is
//!   declared `owned Widget` (row 1: Owned), so the store is a fresh owned value, not the
//!   receiver's borrow. Admitting twin of s28_6_9552.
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
    r := sh.Get().Dup();
    Console.WriteLine(r!.N);
  end Run;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    h.Run();
  end Main;
end Program;
