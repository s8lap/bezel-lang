//! case: s17_12_0005
//! doc: spec
//! section: 17.12
//! title: a generic expression-bodied method that throws unwinds past a using binding and a live string local
//! rule: `throw` is an expression.
//! cites: 17.12, 22.2, 31.2, 28.3, 14.1
//! expect: run
//! output: 5
//!   5
//! notes: Harvested from the #9922 review (rev-c09-9922, probe generic_arrow_throw_using_and_string_live_9922,
//!   5 iterations in place of 200). `Bad<T>` has the arrow body `=> throw ...` (22.2: the expression
//!   replaces the block; 17.12: `throw` is an expression valid in any expression position). Helper's
//!   `using var r` is disposed on the unwind edge (28.3), running Res's destructor once per call. Trace.
//!   Each of the 5 iterations: Bad<int> throws InvalidOperationException, the arm adds 1: acc = 5.
//!   Destructor runs once per iteration: Counter.D = 5.
module Conf;

public class Counter
  public static D: int := 0;
  public static F: int := 0;
end Counter;

public class Res
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
  destructor
    Counter.D := Counter.D + 1;
  end destructor;
end Res;

public class Program
  public static method Bad<T>(k: T): string => throw new InvalidOperationException("x");

  public static method Helper(i: int): int
    var s := "s" + i.ToString();
    using var r := new Res(i);
    var n := s.Length + Bad<int>(i).Length + r.N;
    return n;
  end Helper;

  public static method Main()
    var acc := 0;
    for var i in 0..<5 do
      try
        acc := acc + Helper(i);
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
    end for;
    Console.WriteLine(acc);
    Console.WriteLine(Counter.D);
  end Main;
end Program;
