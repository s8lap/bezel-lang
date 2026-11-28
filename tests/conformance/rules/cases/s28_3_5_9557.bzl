//! case: s28_3_5_9557
//! doc: spec
//! section: 28.3.5
//! title: an `OwningStack<T>.Pop()` result, declared `owned T`, is stored into an `owned` field
//! rule: `owned T` over a non-mint-announcing type
//! cites: 28.3.4, 28.6
//! expect: run
//! stdout: 7
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe
//!   a8_stack_pop_owning_admit_borrowing_reject). Stdlib 2.19 declares `Pop(): owned T;
//!   transfers out`, so the stored value is owned (row 1). Admitting twin of s28_6_9553
//!   (First) at the same receiver family.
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
    using var s := new OwningStack<Widget>();
    s.Push(new Widget());
    r := s.Pop();
    Console.WriteLine(r!.N);
  end Run;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    h.Run();
  end Main;
end Program;
