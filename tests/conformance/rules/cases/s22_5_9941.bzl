//! case: s22_5_9941
//! doc: spec
//! section: 22.5
//! title: named arguments reordered at a generic extension method and at its T-returning sibling
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 14.5, 26.4
//! expect: run
//! output: k/2.5/7
//!   3.5
//! issue: 9328
//! notes: Harvested from the rev-m38 (#9328) review (probe p05; written fresh from 22.5)
module Conf;
// trace: s.Tag(n := 7, x := 2.5): this = "k", T = double: "k/2.5/7". Ret(x := 3.5, n := 1) returns x, a double: 3.5.

extension string
  public method Tag<T>(x: T, n: int): string
    return this + "/" + x.ToString() + "/" + n.ToString();
  end Tag;
  public method Ret<T>(n: int, x: T): T
    return x;
  end Ret;
end;

public class Program
  public static method Main()
    var s := "k";
    Console.WriteLine(s.Tag(n := 7, x := 2.5));
    var d: double := s.Ret(x := 3.5, n := 1);
    Console.WriteLine(d.ToString());
  end Main;
end Program;
