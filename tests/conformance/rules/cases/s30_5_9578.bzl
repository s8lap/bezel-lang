//! case: s30_5_9578
//! doc: spec
//! section: 30.5
//! title: a string local mutated by a lambda in one branch and returned at body scope reads
//!   intact
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)),
//!   `string`, or runtime-managed T: produced as today; no ownership obligation crosses the
//!   await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1801
//! issue: 9756
//! notes: Harvested from the #9756 review (r43-rev-c202ff-9756, probe m04). An async method whose
//!   `return` yields a string local that a lambda captured hands the awaiter a value with no
//!   ownership obligation: the string read through `.Result` must be intact, so each pass
//!   contributes the returned text's length and the program prints a total. Hand trace (sum
//!   over j in 0..299 of the length of what Use returns; len(p) is 2 plus the digits of j,
//!   and the digit counts over 0..299 add to 790): t is always returned: length(p) + 1, plus
//!   one more when n > 4. Sum of (len(p) + 1) = 1390 + 300 = 1690; n in 5..7 for 111 values
//!   of j (37 full cycles of 8, 3 each; j = 296..299 have n 0..3): 1690 + 111 = 1801.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    if n > 4 then
      var f := lambda() => do t := t + "w"; end;
      var w := await Tick();
      f();
    else
      var w2 := await Tick();
    end if;
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Program.Use("pp" + j.ToString(), j mod 8).Result.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
