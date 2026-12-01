//! case: s17_12_0006
//! doc: spec
//! section: 17.12
//! title: a throwing generic arrow method inside try-finally runs the finally and the using disposal
//! rule: `throw` is an expression.
//! cites: 17.12, 22.2, 31.2, 28.3, 14.1
//! expect: run
//! output: 5
//!   5
//!   5
//! notes: Harvested from the #9922 review (rev-c09-9922, probe generic_arrow_throw_try_finally_9922, 5
//!   iterations in place of 200). Same `Bad<T>` as s17_12_0005, now thrown from inside a `try` with a
//!   `finally` (31.2) that holds a `using var`. Trace. Per iteration: Bad<int> throws, the finally
//!   adds 1 to F, the using binding is disposed (D + 1), and the caller's arm adds 1 to acc. After 5
//!   iterations: acc = 5, D = 5, F = 5.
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
    try
      using var r := new Res(i);
      var t := "t" + i.ToString();
      return s.Length + t.Length + Bad<int>(i).Length;
    finally
      Counter.F := Counter.F + 1;
    end try;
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
    Console.WriteLine(Counter.F);
  end Main;
end Program;
