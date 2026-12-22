//! case: s28_14_2715
//! doc: spec
//! section: 28.14
//! title: a forward that is the whole operand of a return statement
//! rule: A forward whose call is the value the callee returns — the whole expression body, or the whole operand of a `return`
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
  public method OnChanged(scoped h: (double) -> ()): owned Subscription
    return _changed.Subscribe(h);
  end OnChanged;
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
      using var s := hub.OnChanged(lambda(x) => c.Hit());
      hub.Raise();
      total := total + c.Count();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
