//! case: s14_5_0024
//! doc: spec
//! section: 14.5
//! title: a generic body's call binds U := Dictionary<T, S> and types the un-annotated lambda
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.1, 26.5
//! expect: run
//! output: 2
//! notes: Harvested from rev-m93b (#10142, #10159). Admitting control: inside a generic body the enclosing type parameters are rigid, so a binding built over them is closed.
module Conf;
// trace: Phase 1 binds U := Dictionary<T,S>, a type built only over the body's rigid type parameters, so the lambda's one parameter position is closed and m is a Dictionary<T,S>. Its Count is int, so R := int. Go<string,int> over two entries prints 2.
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;
end Util;

public class Program

  public static method Go<T, S>(d: Dictionary<T, S>): int
    return Util.Wrap2(d, lambda(m) => m.Count);
  end Go;
  public static method Main()

    using var d := new Dictionary<string, int>();
    d["a"] := 1;
    d["b"] := 2;
    Console.WriteLine(Go<string, int>(d).ToString());
  end Main;
end Program;
