//! case: s39_2_6417
//! doc: spec
//! section: 39.2
//! title: a loop may give the payload of a match to a call and then replace the choice
//! rule: A borrow is live at a consume site when some path from the site reaches a later use
//!   of it
//! cites: 19.3, 35.5, 39.2
//! expect: run
//! output: 6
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
public class Reader
  public method Read(item: R): int => item.N;
end Reader;

public class Program
  public static method Main()
    using var reader := new Reader();
    var slot := Slot.Full(new R(1));
    var sum := 0;
    for var i in 2..4 do
      case slot of
        Full(var item) => do sum := sum + reader.Read(item); slot := Slot.Full(new R(i)); end,
        Empty => ()
      end case;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
