//! case: s7_5_9921
//! doc: spec
//! section: 7.5
//! title: `?.IsReadOnly` through a generic collection-interface parameter is null for a null receiver
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 4.1, 18.5
//! expect: run
//! output: False
//!   True
//!   ro=False
//!   ro=null
//! issue: 8614
module Conf;

public class Program
  public static method F<T>(c: ICollection<T>?): bool
    return c?.IsReadOnly ?? true;
  end F;

  public static method G<T>(c: IList<T>?): string
    return $"ro={c?.IsReadOnly}";
  end G;

  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: ICollection<int>? := a;
    var n: ICollection<int>? := null;
    Console.WriteLine(F(c));
    Console.WriteLine(F(n));
    var l: IList<int>? := a;
    var ln: IList<int>? := null;
    Console.WriteLine(G(l));
    Console.WriteLine(G(ln));
  end Main;
end Program;
