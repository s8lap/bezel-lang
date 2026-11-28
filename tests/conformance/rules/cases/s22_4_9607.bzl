//! case: s22_4_9607
//! doc: spec
//! section: 22.4
//! title: a string result of a method with an out-var recipient that is never returned is read normally
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 22.3, 28.9
//! expect: run
//! stdout: 1000
//! issue: 9712
//! notes: Harvested from the #9712 review (control c02): an `out var` string recipient that is never returned. It is the
//!   never-returned control beside the #9712 by-name-return shape. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
//!   s = "o" + digit has 2 characters, so each call returns "none2" (5 characters).
module Conf;

public class Program
  public static method Fill(out r: string, n: int)
    r := "o" + n.ToString();
  end Fill;

  public static method Use(n: int): string
    Fill(out var s, n);
    return "none" + s.Length.ToString();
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
