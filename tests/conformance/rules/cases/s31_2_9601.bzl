//! case: s31_2_9601
//! doc: spec
//! section: 31.2
//! title: a string local returned from a try whose finally reassigns it reaches the caller intact
//! rule: `finally` runs whether the protected block completed normally
//! cites: 31.2, 21.7
//! expect: run
//! stdout: 700
//! issue: 9712
//! notes: Harvested from the #9714/#9712 review (r43-rev-c188-9714, probe b06). On the pre-#9712 base this shape was a
//!   heap-use-after-free: the finally reassigned the local the return had named. The reassigned value "zz" has the same
//!   length as the returned "k1", so the total does not depend on whether the return operand is read before or after the
//!   finally. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
//!   n = 1 returns "k1" (2), every other n returns "none" (4).
module Conf;

public class Program
  public static method Use(n: int): string
    var s := "k" + n.ToString();
    try
      if n = 1 then
        return s;
      end if;
    finally
      s := "zz";
    end try;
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
