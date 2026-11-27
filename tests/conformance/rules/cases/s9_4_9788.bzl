//! case: s9_4_9788
//! doc: spec
//! section: 9.4
//! title: a member returning a fresh interpolation of the receiver component yields a string that
//!   outlives it
//! rule: `this` binds a **borrow of the receiver value**
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 213
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe r18_member_interp_fresh_kept). Show
//!   returns $"<{V}>", a fresh string; keep holds the last one, "<abcdefgh199>" (13 chars). 200 *
//!   b.K = 200, plus 13: 213. Leak-only on base.
module Conf;

public record Box(V: string, K: int)
  public method Show(): string => $"<{V}>";
end Box;

public class Program
  public static method Main()
    var keep := "";
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      keep := b.Show();
      total := total + b.K;
    end for;
    total := total + keep.Length;
    Console.WriteLine(total);
  end Main;
end Program;
