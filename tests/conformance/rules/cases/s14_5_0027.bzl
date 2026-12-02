//! case: s14_5_0027
//! doc: spec
//! section: 14.5
//! title: a nested phase-2 call in a generic body binds the inner U := Array<T>
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.1, 26.5
//! expect: run
//! output: 42
//! notes: Harvested from rev-m93b (#10142, #10159). Admitting control: inside a generic body the enclosing type parameters are rigid, so a binding built over them is closed.
module Conf;
// trace: Outer U := Array<Array<T>>, so a[0] is Array<T>; the inner call binds U := Array<T>, b[0] is a T, R := T for both calls. Go<int> returns xss[0][0] = 42.
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;
end Util;

public class Program

  public static method Go<T>(xss: Array<Array<T>>): T
    return Util.Wrap2(xss, lambda(a) => Util.Wrap2(a[0], lambda(b) => b[0]));
  end Go;
  public static method Main()

    var xss: Array<Array<int>> := [[42, 2], [3]];
    Console.WriteLine(Go<int>(xss).ToString());
  end Main;
end Program;
