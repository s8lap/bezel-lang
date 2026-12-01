//! case: s17_12_0007
//! doc: spec
//! section: 17.12
//! title: a method reference to a generic expression-bodied method that throws raises at the call
//! rule: `throw` is an expression.
//! cites: 17.12, 22.2, 31.2, 28.3, 14.1
//! expect: run
//! output: 5
//! notes: Harvested from the #9922 review (rev-c09-9922, probe generic_arrow_throw_method_reference_9922,
//!   5 iterations in place of 200). `f` is a method reference (27.6) to `Program.Bad<int>`, whose body is
//!   `=> throw ...` (17.12). Trace. Each call `f(i)` raises InvalidOperationException before `.Length`
//!   is read, and the arm adds 1: after 5 iterations acc = 5. The live `s` local is released on the
//!   unwind edge (28.3).
module Conf;

public class Program
  public static method Bad<T>(k: T): string => throw new InvalidOperationException("x");

  public static method Main()
    var acc := 0;
    var f: (int) -> string := Program.Bad<int>;
    for var i in 0..<5 do
      var s := "s" + i.ToString();
      try
        acc := acc + f(i).Length + s.Length;
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
