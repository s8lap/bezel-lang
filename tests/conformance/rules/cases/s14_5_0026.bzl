//! case: s14_5_0026
//! doc: spec
//! section: 14.5
//! title: a generic body's call binds U := Box<T> for a declared generic record
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.1, 26.5
//! expect: run
//! output: 42
//! notes: Harvested from rev-m93b (#10142, #10159). Admitting control: inside a generic body the enclosing type parameters are rigid, so a binding built over them is closed.
module Conf;
// trace: U := Box<T>, x is Box<T>, x.V is a T, so R := T and Go<int> returns the record's V, 42.
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;
end Util;

public record Box<T>(V: T);

public class Program

  public static method Go<T>(b: Box<T>): T
    return Util.Wrap2(b, lambda(x) => x.V);
  end Go;
  public static method Main()

    var b := new Box<int>(42);
    Console.WriteLine(Go<int>(b).ToString());
  end Main;
end Program;
