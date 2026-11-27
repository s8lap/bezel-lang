//! case: s9_4_9783
//! doc: spec
//! section: 9.4
//! title: a member returning this yields a copy that names the live string after the local is
//!   overwritten
//! rule: its own bytes, the references it holds included
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe r17_member_returns_this_kept). keep
//!   is reassigned each iteration with b.Me(), a copy of b; the loop's b and s then go out of
//!   scope. Me is not called for K: total 200 * b.K = 200, plus keep.V.Length = 11
//!   ("abcdefgh199"): 211. Leak-only on base.
module Conf;

public record Box(V: string, K: int)
  public method Me(): Box => this;
end Box;

public class Program
  public static method Main()
    var keep := new Box("init", 0);
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      keep := b.Me();
      total := total + b.K;
    end for;
    total := total + keep.V.Length;
    Console.WriteLine(total);
  end Main;
end Program;
