//! case: s15_4_7802
//! doc: spec
//! section: 15.4
//! title: a literal at a constructor parameter position is admitted, then a member read on the result (#10154)
//! rule: A collection literal has no standalone type.
//! cites: 15.4
//! expect: run
//! stdout: 3
module Conf;

public class Box
  private _n: int;
  public constructor(xs: Array<int>) _n := xs.Count; end constructor;
  public method N(): int => _n;
end Box;

public class C
  public static method Main()
    using var b := new Box([1, 2, 3]);
    Console.WriteLine(b.N().ToString());
  end Main;
end C;
