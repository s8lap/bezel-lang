//! case: s21_7_9604
//! doc: spec
//! section: 21.7
//! title: a string accumulator returned from inside a while loop reaches the caller
//! rule: unaffected by `do ... end`, loops, `case` arms, and `try`/`catch`/`finally`
//! cites: 21.7, 21.3, 28.9
//! expect: run
//! stdout: 500
//! issue: 9712
//! notes: Harvested from the #9712 review (control b14): each loop pass reassigns the local and the return is under a branch.
//!   The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
//!   The returned string has n + 1 characters.
module Conf;

public class Program
  public static method Use(n: int): string
    var s := "";
    var i := 0;
    while i < 5 do
      s := s + "a";
      if i = n then
        return s;
      end if;
      i := i + 1;
    end while;
    return "none";
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var r := Use(j mod 4);
      total := total + r.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
