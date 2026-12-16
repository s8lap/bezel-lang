//! case: s9_4_6005
//! doc: spec
//! section: 9.4
//! title: two member calls on one by-value record parameter each read the payload
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 41180
//! notes: Harvested from the #10515 review (rev-m179, probe a10_two_calls). A plain parameter is a borrow, so a
//!   second member call on it must still see the live payload.
module Conf;
// trace: F() = len("r{i}") + i. Take = 2 * F. Lengths: i 0..9 give 2 chars (10 * 2 = 20), i 10..99 give 3 (90 * 3 =
// 270), i 100..199 give 4 (100 * 4 = 400): 690. Sum of i over 0 through 199 = 19900. Total = 2 * (690 + 19900) =
// 41180.

public record Rec(N: int, S: string)
  public method F(): int
    return this.S.Length + this.N;
  end F;
end Rec;

public class Program
  public static method Take(e: Rec): int
    return e.F() + e.F();
  end Take;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var r := new Rec(i, $"r{i}");
      total := total + Take(r);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
