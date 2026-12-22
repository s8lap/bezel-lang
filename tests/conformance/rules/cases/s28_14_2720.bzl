//! case: s28_14_2720
//! doc: spec
//! section: 28.14
//! title: a Register call bounded by its token receiver admits capture-free callbacks only
//! rule: A bounding object that is none of the admitted resolutions … admits no capture-bearing arguments (capture-free callbacks are always admitted)
//! cites: 28.14, 6.1
//! expect: reject
//! diagnostic: 28.14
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
public class Program
  public static method Main()
    using var src := new CancellationTokenSource();
    var c := new Counter2();
    var tok := src.Token;
    var s := tok.Register(lambda() => c.Hit());
    src.Cancel();
    s.Dispose();
  end Main;
end Program;
