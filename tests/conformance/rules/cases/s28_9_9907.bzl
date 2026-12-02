//! case: s28_9_9907
//! doc: spec
//! section: 28.9
//! title: function values copied out of an Array into a Dictionary stay callable after the Array is cleared
//! rule: Function-typed fields, parameters, and locals are not subject to
//!   `owned` annotations and carry no disposal obligation
//! cites: 28.11
//! expect: run
//! output: 9
//! issue: 9543
module Conf;

import System.Collections;
type Fn := () -> int;

public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;

public class Program
  static method Mk(k: int): Fn
    return lambda() => k;
  end Mk;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 3 do
      var hb := new H(i);
      var a := new Array<Fn>();
      a.Add(Program.Mk(i));
      a.Add(hb.cb);
      var d := a.ToDictionary(lambda(f: Fn) => f());
      a.Clear();
      hb.cb := lambda() => 0;
      t := t + d[i]() + d[i + 1]();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
