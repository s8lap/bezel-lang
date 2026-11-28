//! case: s30_5_9579
//! doc: spec
//! section: 30.5
//! title: two string locals mutated by one lambda, either returned, read intact through Result
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)),
//!   `string`, or runtime-managed T: produced as today; no ownership obligation crosses the
//!   await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1398
//! issue: 9756
//! notes: Harvested from the #9756 review (r43-rev-c202ff-9756, probe m05). An async method whose
//!   `return` yields a string local that a lambda captured hands the awaiter a value with no
//!   ownership obligation: the string read through `.Result` must be intact, so each pass
//!   contributes the returned text's length and the program prints a total. Hand trace (sum
//!   over j in 0..299 of the length of what Use returns; len(p) is 2 plus the digits of j,
//!   and the digit counts over 0..299 add to 790): n = 3 (38 values) and n = 4 (37 values)
//!   return a string of length 4 + digits(j): 38*4 + 100 = 252 and 37*4 + 98 = 246; the
//!   other 225 values return "none": 900. Total 252 + 246 + 900 = 1398.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    var u := p + "y";
    if n > 1 then
      var f := lambda() => do t := t + "w"; u := u + "v"; end;
      var w := await Tick();
      f();
      if n = 3 then
        return t;
      end if;
      if n = 4 then
        return u;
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
