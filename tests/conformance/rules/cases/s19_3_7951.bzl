//! case: s19_3_7951
//! doc: spec
//! section: 19.3
//! title: a borrow may be assigned to a pattern binding
//! rule: the bound name is a borrow whose source is the scrutinee's source
//! cites: 19.3, 36.3
//! expect: run
//! output: 2
//!   disposed 2
//!   disposed 1
//! issue: 11618
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public choice Slot
  Full(V: Item),
  Empty;
end Slot;

public class Program
  static method Read(s: Slot, other: Item): int
    var n := 0;
    case s of
      Full(var v) => do
        v := other;
        n := v.N;
      end,
      Empty => do end
    end case;
    return n;
  end Read;

  public static method Main()
    using var a := new Item(1);
    using var b := new Item(2);
    Console.WriteLine(Read(Slot.Full(a), b));
  end Main;
end Program;
