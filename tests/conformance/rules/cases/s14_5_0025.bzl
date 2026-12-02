//! case: s14_5_0025
//! doc: spec
//! section: 14.5
//! title: a generic body's call binds U := Array<Array<T>> and the lambda indexes both levels
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.1, 26.5
//! expect: run
//! output: 42
//! notes: Harvested from rev-m93b (#10142, #10159). Admitting control: inside a generic body the enclosing type parameters are rigid, so a binding built over them is closed.
module Conf;
// trace: U := Array<Array<T>>, so a is Array<Array<T>> and a[1][0] is a T, binding R := T; Go<int> returns the first element of the second inner array, 42.
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;
end Util;

public class Program

  public static method Go<T>(xss: Array<Array<T>>): T
    return Util.Wrap2(xss, lambda(a) => a[1][0]);
  end Go;
  public static method Main()

    var xss: Array<Array<int>> := [[1, 2], [42, 3]];
    Console.WriteLine(Go<int>(xss).ToString());
  end Main;
end Program;
