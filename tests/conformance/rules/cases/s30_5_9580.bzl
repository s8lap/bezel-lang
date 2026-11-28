//! case: s30_5_9580
//! doc: spec
//! section: 30.5
//! title: a string local mutated by a lambda created in each loop pass and returned from the loop
//!   reads intact
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)),
//!   `string`, or runtime-managed T: produced as today; no ownership obligation crosses the
//!   await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1612
//! issue: 9756
//! notes: Harvested from the #9756 review (r43-rev-c202ff-9756, probe m06). An async method whose
//!   `return` yields a string local that a lambda captured hands the awaiter a value with no
//!   ownership obligation: the string read through `.Result` must be intact, so each pass
//!   contributes the returned text's length and the program prints a total. Hand trace (sum
//!   over j in 0..299 of the length of what Use returns; len(p) is 2 plus the digits of j,
//!   and the digit counts over 0..299 add to 790): pass i appends one more w before the
//!   test, so the string returned at i = n has length len(p) + n + 2 = 4 + n + digits(j) for
//!   n = 0, 1, 2 (38 values of j each); n = 3..7 (186 values) return "none". n=0: 38*4 + 99
//!   = 251; n=1: 38*5 + 99 = 289; n=2: 38*6 + 100 = 328; none: 186*4 = 744. Total 1612.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    var i := 0;
    while i < 3 do
      var f := lambda() => do t := t + "w"; end;
      var w := await Tick();
      f();
      if i = n then
        return t;
      end if;
      i := i + 1;
    end while;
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
