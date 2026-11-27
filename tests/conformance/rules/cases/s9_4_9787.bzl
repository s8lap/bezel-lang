//! case: s9_4_9787
//! doc: spec
//! section: 9.4
//! title: member calls that only read the receiver, directly and through a parameter, read the live
//!   string
//! rule: `this` binds a **borrow of the receiver value**
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 4580
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe r29_two_member_calls_and_param;
//!   this is the fix's own shape, the boundary of the escape cases above). Per iteration: b.Key()
//!   = 1, b.VLen() = n, Use(b) = n + 1, where n is the length of "abcdefgh" + i. Sum of n over i
//!   in 0..199: 200 * 8 + 10 * 1 + 90 * 2 + 100 * 3 = 2090. Total 2 * 2090 + 2 * 200 = 4580.
//!   Leak-only on base.
module Conf;

public record Box(V: string, K: int)
  public method Key(): int => K;

  public method VLen(): int => V.Length;
end Box;

public class Program
  public static method Use(b: Box): int => b.VLen() + b.Key();

  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + b.Key() + b.VLen() + Program.Use(b);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
