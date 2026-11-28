//! case: s27_5_9686
//! doc: spec
//! section: 27.5
//! title: a reader lambda sees the writer lambda's modification and the enclosing body sees it too
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 665
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e13_reader_lambda_returns_t). Leak-only on
//!   the base (stdout identical): the fix is a release fix, so this row pins the returned string lengths.
//!   p is the 'pp' + j string, n = j mod 8, the sum is over j in 0..<100.
module Conf;

public class Program
  public static method Use(p: string, n: int): string
    var t := p + "x";
    var w := lambda() => do t := t + "w"; end;
    var r := lambda() => t;
    w();
    if n = 3 then
      return r();
    end if;
    if n = 4 then
      return t;
    end if;
    w();
    return r();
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
