//! case: s22_5_7801
//! doc: spec
//! section: 22.5
//! title: an omitted constructor parameter with a collection-literal default is materialized at each call
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 15.4
//! expect: run
//! stdout: t=600
module Conf;

public class X
  private _n: int;
  public constructor(xs: Array<int> := [7, 8, 9])
    _n := xs.Count;
  end;
  public method N(): int => _n;
end X;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      var x := new X();
      t := t + x.N();
    end;
    Console.WriteLine($"t={t}");
    return 0;
  end Main;
end Program;
