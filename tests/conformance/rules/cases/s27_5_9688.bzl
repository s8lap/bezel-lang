//! case: s27_5_9688
//! doc: spec
//! section: 27.5
//! title: a recursive call inside a lambda that writes the captured string assigns the recursive result
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 100
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e11_recursion). Leak-only on the base
//!   (stdout identical): the fix is a release fix, so this row pins the returned string lengths. p is the
//!   'pp' + j string, n = j mod 8, the sum is over j in 0..<100.
module Conf;

public class Program
  public static method Rec(p: string, n: int): string
    var t := p + "x";
    if n > 0 then
      var f := lambda() => do t := Rec(t, n - 1); end;
      f();
      if n mod 2 = 1 then
        return t;
      end if;
    end if;
    return "e";
  end Rec;

  public static method Use(p: string, n: int): string
    return Rec(p, n);
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 100 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
