//! case: s38_3_6401
//! doc: spec
//! section: 38.3
//! title: an owned choice parameter may be assigned to itself and to a selection that keeps it
//! rule: a right-hand side that itself moves the local is a no-op
//! cites: 38.3, 35.4
//! expect: run
//! output: 7
//!   8
//!   0
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;
public choice Slot
  Full(owned Item: R),
  Empty;
end Slot;

public class Program
  static method Same(owned slot: Slot): int
    slot := slot;
    return (case slot of Full(var item) => item.N, Empty => 0);
  end Same;

  static method Pick(owned slot: Slot, keep: bool): int
    slot := (if keep then slot else Slot.Empty);
    return (case slot of Full(var item) => item.N, Empty => 0);
  end Pick;

  public static method Main()
    Console.WriteLine(Program.Same(Slot.Full(new R(7))));
    Console.WriteLine(Program.Pick(Slot.Full(new R(8)), true));
    Console.WriteLine(Program.Pick(Slot.Full(new R(9)), false));
  end Main;
end Program;
