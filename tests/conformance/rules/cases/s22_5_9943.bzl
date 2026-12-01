//! case: s22_5_9943
//! doc: spec
//! section: 22.5
//! title: reordered named arguments at a generic instance and a generic static method of a generic class
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 14.5, 14.1
//! expect: run
//! output: 3bv
//!   2.5/7/bv
//!   2.5/7
//!   4.5
//! issue: 9328
//! notes: Harvested from the rev-m38 (#9328) review (probe p04; written fresh from 22.5 (constructor named
//!   arguments, then instance and static generic methods))
module Conf;
// trace: new Box<string>(v := "bv", n := 3): N=3, V="bv": "3bv". Put(n := 7, x := 2.5): "2.5/7/bv". SPut(n := 7, x := 2.5): "2.5/7".
// trace: Get(x := 4.5, n := 1) returns x: 4.5.

public class Box<U>
  public readonly property V: U;
  public readonly property N: int;
  public constructor(n: int, v: U)
    V := v;
    N := n;
  end constructor;
  public method Put<T>(x: T, n: int): string
    return x.ToString() + "/" + n.ToString() + "/" + V.ToString();
  end Put;
  public static method SPut<T>(x: T, n: int): string
    return x.ToString() + "/" + n.ToString();
  end SPut;
  public method Get<T>(n: int, x: T): T
    return x;
  end Get;
end Box;

public class Program
  public static method Main()
    var b := new Box<string>(v := "bv", n := 3);
    Console.WriteLine(b.N.ToString() + b.V);
    Console.WriteLine(b.Put(n := 7, x := 2.5));
    Console.WriteLine(Box<string>.SPut(n := 7, x := 2.5));
    var d: double := b.Get(x := 4.5, n := 1);
    Console.WriteLine(d.ToString());
  end Main;
end Program;
