//! case: s17_13_9606
//! doc: spec
//! section: 17.13
//! title: a returned string local whose result the caller discards does not disturb the next call
//! rule: It is a *discard* — a sink that consumes or ignores a value without binding it.
//! cites: 17.13, 21.7, 28.9
//! expect: run
//! stdout: 700
//! issue: 9712
//! notes: Harvested from the #9712 review (probe b22, the discarded-result shape). The discard drops the returned string
//!   unbound; the second call of the same pass is read normally. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
module Conf;

public class Program
  public static method Use(n: int): string
    var s := "k" + n.ToString();
    if n = 1 then
      return s;
    end if;
    return "none";
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      _ := Use(j mod 4);
      total := total + Use(j mod 4).Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
