//! case: s21_7_9605
//! doc: spec
//! section: 21.7
//! title: a string local returned by name or through a generic identity call reaches the caller
//! rule: A method or accessor with a return type must `return expression;` on every exit path.
//! cites: 21.7, 14.5, 28.9
//! expect: run
//! stdout: 600
//! issue: 9712
//! notes: Harvested from the #9712 review (probe b32). The local is returned through a generic call on one branch and by name on
//!   another; the generic call is not a bare by-name return, so the callee still owns the local's reference.
//!   The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
module Conf;

public class Program
  public static method Id<T>(x: T): T
    var y := x;
    return y;
  end Id;

  public static method Use(n: int): string
    var s := "k" + n.ToString();
    if n = 1 then
      return Id(s);
    end if;
    if n = 2 then
      return s;
    end if;
    return "none";
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4).Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
