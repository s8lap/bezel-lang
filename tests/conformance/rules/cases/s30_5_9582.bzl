//! case: s30_5_9582
//! doc: spec
//! section: 30.5
//! title: a string local captured read-only by a body-scope lambda and returned at body scope
//!   reads intact
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)),
//!   `string`, or runtime-managed T: produced as today; no ownership obligation crosses the
//!   await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1362
//! issue: 9756
//! notes: Harvested from the #9756 review (r43-rev-c202ff-9756, probe r20). An async method whose
//!   `return` yields a string local that a lambda captured hands the awaiter a value with no
//!   ownership obligation: the string read through `.Result` must be intact, so each pass
//!   contributes the returned text's length and the program prints a total. Hand trace (sum
//!   over j in 0..299 of the length of what Use returns; len(p) is 2 plus the digits of j,
//!   and the digit counts over 0..299 add to 790): n = j; t has length 3 + digits(j) and is
//!   returned for the 100 multiples of 3 in 0..299 (j = 0 gives "pp0x", 4): 558 + 4 = 562;
//!   the other 200 return "none": 800. Total 1362.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    var f := lambda() => t.Length;
    var w := await Tick();
    if n mod 3 = 0 then
      return t;
    end if;
    return "none";
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Program.Use("pp" + j.ToString(), j).Result.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
