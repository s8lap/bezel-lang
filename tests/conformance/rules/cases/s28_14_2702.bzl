//! case: s28_14_2702
//! doc: spec
//! section: 28.14
//! title: a method without an owned return stores a scoped callback in a field of this
//! rule: an instance or extension method whose return is not `owned`: the receiver, `this`
//! cites: 28.14
//! expect: run
//! stdout: 200
//! issue: 9275
module Conf;

public class Counter2
  private _n: int := 0;
  public method Hit()
    _n := _n + 1;
  end Hit;
  public method Count(): int => _n;
end Counter2;

public class Keeper
  private scoped _h: ((double) -> ())?;
  public method Keep(scoped h: (double) -> ())
    _h := h;
  end Keep;
  public method Fire()
    _h?(1.0);
  end Fire;
end Keeper;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var c := new Counter2();
      using var k := new Keeper();
      k.Keep(lambda(x) => c.Hit());
      k.Fire();
      total := total + c.Count();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
