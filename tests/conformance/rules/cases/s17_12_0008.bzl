//! case: s17_12_0008
//! doc: spec
//! section: 17.12
//! title: a throwing generic arrow method in one arm of an if-expression raises only on that arm
//! rule: `throw` is an expression.
//! cites: 17.12, 22.2, 31.2, 28.3, 14.1, 20
//! expect: run
//! output: 9
//! notes: Harvested from the #9922 review (rev-c09-9922, probe generic_arrow_throw_in_if_expression_9922,
//!   6 iterations in place of 200, unused BadT/BadN dropped). The `(if c then a else b)` expression
//!   (§20) evaluates only the selected arm, so `Bad<int>(i)` is raised only for even i. Trace. i = 0, 2, 4:
//!   Bad throws, the arm adds 1 each: 3. i = 1, 3, 5: t = "x" + i is 2 characters, so adds 2 each: 6.
//!   Total 9.
module Conf;

public class Program
  public static method Bad<T>(k: T): string => throw new InvalidOperationException("x");

  public static method Main()
    var acc := 0;
    for var i in 0..<6 do
      try
        var t := (if i mod 2 = 0 then Bad<int>(i) else "x" + i.ToString());
        acc := acc + t.Length;
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
