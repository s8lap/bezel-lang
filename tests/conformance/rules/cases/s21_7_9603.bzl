//! case: s21_7_9603
//! doc: spec
//! section: 21.7
//! title: a string local returned from inside a loop reaches the caller
//! rule: A method or accessor with a return type must `return expression;` on every exit path.
//! cites: 21.7, 21.4, 28.9
//! expect: run
//! stdout: 400
//! issue: 9712
//! notes: Harvested from the #9712 review (control b03): the return sits in a loop whose index always reaches n, so every
//!   call returns the local. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
module Conf;

public class Program
  public static method Use(n: int): string
    var s := "k" + n.ToString();
    for var i in 0 ..< 4 do
      if i = n then
        return s;
      end if;
    end for;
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
