//! case: s27_5_9687
//! doc: spec
//! section: 27.5
//! title: a lambda nested in a lambda writes the outer body's captured string
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 177
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e16_nested_lambda_writer). Leak-only on
//!   the base (stdout identical): the fix is a release fix, so this row pins the returned string lengths.
//!   p is the 'pp' + j string, n = j mod 8, the sum is over j in 0..<100.
module Conf;

public class Program
  public static method Use(p: string, n: int): string
    var t := p + "x";
    var outer := lambda() => do
      var inner := lambda() => do t := t + "i"; end;
      inner();
      inner();
    end;
    if n > 2 then
      outer();
      if n = 3 then
        return t;
      end if;
    end if;
    return "e";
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
