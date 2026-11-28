//! case: s21_7_9602
//! doc: spec
//! section: 21.7
//! title: a string local returned on every branch of an if reaches the caller
//! rule: A method or accessor with a return type must `return expression;` on every exit path.
//! cites: 21.7, 28.9
//! expect: run
//! stdout: 400
//! issue: 9712
//! notes: Harvested from the #9712 review (r43-rev-c188-9714, control b01), the every-path control for the #9712 fix: the
//!   local is returned on every path, so it is never given back by the callee. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
//!   Each pass returns "k" plus one digit: 2 characters, 200 passes.
module Conf;

public class Program
  public static method Use(n: int): string
    var s := "k" + n.ToString();
    if n = 1 then
      return s;
    else
      return s;
    end if;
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
