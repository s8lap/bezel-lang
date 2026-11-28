//! case: s30_5_9577
//! doc: spec
//! section: 30.5
//! title: a string local mutated by a lambda and returned reads intact through a bound task's Result
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)),
//!   `string`, or runtime-managed T: produced as today; no ownership obligation crosses the
//!   await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1300
//! issue: 9756
//! notes: Harvested from the #9756 review (r43-rev-c202ff-9756, probe m03). An async method whose
//!   `return` yields a string local that a lambda captured hands the awaiter a value with no
//!   ownership obligation: the string read through `.Result` must be intact, so each pass
//!   contributes the returned text's length and the program prints a total. Hand trace (sum
//!   over j in 0..299 of the length of what Use returns; len(p) is 2 plus the digits of j,
//!   and the digit counts over 0..299 add to 790): n = j mod 8; only n = 3 (38 values of j,
//!   digit sum 100) returns t = p + "xw" of length 4 + digits: 38*4 + 100 = 252; the other
//!   262 return "none" (4): 1048. Total 1300.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    if n > 1 then
      var f := lambda() => do t := t + "w"; end;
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
      var tk := Program.Use("pp" + j.ToString(), j mod 8);
      var s := tk.Result;
      total := total + s.Length;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
