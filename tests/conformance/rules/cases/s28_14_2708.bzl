//! case: s28_14_2708
//! doc: spec
//! section: 28.14
//! title: a static method returns a registration on a token
//! rule: a static method's bound is the returned object
//! cites: 28.14, 6.1
//! expect: run
//! stdout: 200
//! issue: 9275
module Conf;

import System.Threading;

public class Counter2
  private _n: int := 0;
  public method Hit()
    _n := _n + 1;
  end Hit;
  public method Count(): int => _n;
end Counter2;

public static class Reg
  public static method OnCancel(tok: CancellationToken, scoped cb: () -> ()): owned Subscription => tok.Register(cb);
end Reg;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var c := new Counter2();
      using var src := new CancellationTokenSource();
      using var s := Reg.OnCancel(src.Token, lambda() => c.Hit());
      src.Cancel();
      total := total + c.Count();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
