//! case: s39_2_6416
//! doc: spec
//! section: 39.2
//! title: an owning choice may not be replaced while a payload that its match borrows is read
//!   later
//! rule: a pattern binding is a borrow whose source is the scrutinee's source
//! cites: 35.5, 39.2
//! expect: reject
//! diagnostic: consume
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
  public static method Main()
    var slot := Slot.Full(new R(1));
    case slot of
      Full(var item) => do slot := Slot.Empty; Console.WriteLine(item.N); end,
      Empty => ()
    end case;
  end Main;
end Program;
