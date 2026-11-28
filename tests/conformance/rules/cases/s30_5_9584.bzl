//! case: s30_5_9584
//! doc: spec
//! section: 30.5
//! title: a string local read by a lambda that writes an int, and returned, reads intact
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)),
//!   `string`, or runtime-managed T: produced as today; no ownership obligation crosses the
//!   await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1262
//! issue: 9756
//! notes: Harvested from the #9756 review (r43-rev-c202ff-9756, probe m10). An async method whose
//!   `return` yields a string local that a lambda captured hands the awaiter a value with no
//!   ownership obligation: the string read through `.Result` must be intact, so each pass
//!   contributes the returned text's length and the program prints a total. Hand trace (sum
//!   over j in 0..299 of the length of what Use returns; len(p) is 2 plus the digits of j,
//!   and the digit counts over 0..299 add to 790): t is never reassigned; n = 3 (38 values
//!   of j) returns p + "x" of length 3 + digits(j): 38*3 + 100 = 214; the other 262 return
//!   "none": 1048. Total 1262.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    var k := 0;
    if n > 1 then
      var f := lambda() => do k := k + t.Length; end;
      var w := await Tick();
      f();
      if n = 3 then
        return t;
      end if;
    end if;
    return "none";
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Program.Use("pp" + j.ToString(), j mod 8).Result.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
