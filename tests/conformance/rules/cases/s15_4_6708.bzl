//! case: s15_4_6708
//! doc: spec
//! section: 15.4
//! title: a collection literal at constructor parameters of constructed non-T formals of a generic class
//! rule: A collection literal has no standalone type. It is well-typed only in a context that provides the target type: a **type annotation**, or the parameter type of a method call.
//! cites: 15.4, 14.1
//! expect: run
//! stdout: 7:2 d=3
//! issue: 10135
module Conf;

public class B2<T>
  protected _n: int;
  protected _xs: Array<T>;
  public constructor(n: int, xs: Array<T>) _n := n; _xs := xs; end constructor;
  public method S(): string => _n.ToString() + ":" + _xs.Count.ToString();
end B2;

public class D2<T>
  protected _d: Dictionary<string, T>;
  public constructor(d: Dictionary<string, T>) _d := d; end constructor;
  public method N(): int => _d.Count;
end D2;

public class C
  public static method Main()
    var b := new B2<string>(7, ["a", "b"]);
    var d := new D2<long>(["x": 1L, "y": 2L, "z": 3L]);
    Console.WriteLine(b.S() + " d=" + d.N().ToString());
  end Main;
end C;
