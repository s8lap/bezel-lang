//! case: s28_2_0030
//! doc: spec
//! section: 28.2
//! title: a stored closure over a disposed variable is rejected at a call-bounded argument
//! rule: Passing such a closure ... after the kill, with no such reassignment between them, is a use of the variable too, where the parameter is call-bounded
//! cites: 28.2, 27.5, 28.14
//! expect: reject
//! diagnostic: after
//! issue: 8709
module Conf;

public class D
  public N: int := 7;
end D;

public class Program
  static method Apply(f: () -> int): int => f();

  public static method Main()
    var d := new D();
    var h := lambda() => d.N;
    d.Dispose();
    Console.WriteLine(Apply(h));
  end Main;
end Program;
