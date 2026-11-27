//! case: s9_4_9782
//! doc: spec
//! section: 9.4
//! title: a member that adds its receiver to an array leaves a kept copy that names the live string
//! rule: its own bytes, the references it holds included
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe r02_member_adds_this_to_array).
//!   Stash adds this to the caller's array, so each stored element is a copy of the receiver value
//!   holding the same string reference. Stash returns K = 1: 200; xs[199].V is "abcdefgh199" (11
//!   chars): 211. Leak-only on base.
module Conf;

public record Box(V: string, K: int)
  public method Stash(xs: Array<Box>): int
    xs.Add(this);
    return K;
  end Stash;
end Box;

public class Program
  public static method Main()
    using var xs := new Array<Box>();
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + b.Stash(xs);
    end for;
    total := total + xs[199].V.Length;
    Console.WriteLine(total);
  end Main;
end Program;
