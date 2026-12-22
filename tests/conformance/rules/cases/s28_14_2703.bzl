//! case: s28_14_2703
//! doc: spec
//! section: 28.14
//! title: a returned forward on an owned field, the captures bounded by the returned handle
//! rule: an instance method whose return is `owned` keeps the callback only by a forward that is both — the returned call, on `this` or on a member chain rooted at `this` through `owned` fields
//! cites: 28.14, 28.10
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
    using var hub := new Hub();
    for var i in 0 ..< 200 do
      var c := new Counter2();
      do
        using var s := hub.OnChanged(lambda(x) => c.Hit());
        hub.Raise();
      end;
      hub.Raise();
      total := total + c.Count();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
