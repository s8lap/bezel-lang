//! case: s28_14_2704
//! doc: spec
//! section: 28.14
//! title: a returned forward on an owned field, the captures bounded by the receiver
//! rule: a caller's `using var t := k.M(…)` resolves the returned object (form 2) and a caller's `x := k.M(…)` the receiver (forms 4/5)
//! cites: 28.14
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
public class Hub
  private owned readonly _changed: EventSource<double> := new();
  public method OnChanged(scoped h: (double) -> ()): owned Subscription => _changed.Subscribe(h);
  public method Raise()
    _changed.Raise(1.0);
  end Raise;
end Hub;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var keep: Subscription? := null;
      var c := new Counter2();
      do
        using var hub := new Hub();
        keep := hub.OnChanged(lambda(x) => c.Hit());
        hub.Raise();
      end;
      total := total + c.Count();
      keep?.Dispose();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
