//! case: s9_4_9784
//! doc: spec
//! section: 9.4
//! title: a member storing a fresh record built from its component into a class field keeps the live
//!   string
//! rule: its own bytes, the references it holds included
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe
//!   r20_member_stores_new_box_of_V_into_field). Do stores new Box(V, 3) into the class field
//!   Kept, a record that holds the receiver's string. Do returns K = 1: 200; Kept!.V is
//!   "abcdefgh199" (11 chars): 211. Leak-only on base.
module Conf;

public class Holder
  public Kept: Box? := null;
end Holder;

public record Box(V: string, K: int)
  public method Do(h: Holder): int
    h.Kept := new Box(V, 3);
    return K;
  end Do;
end Box;

public class Program
  public static method Main()
    using var h := new Holder();
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + b.Do(h);
    end for;
    total := total + h.Kept!.V.Length;
    Console.WriteLine(total);
  end Main;
end Program;
