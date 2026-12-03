//! case: s28_9_7913
//! doc: spec
//! section: 28.9
//! title: a record local reassigned from a field-held function reads the new value each iteration
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9
//! expect: run
//! stdout: 20704
module Conf;

import System;

type Fn := () -> int;

public class H
  public cb: Fn;
  public constructor(k: int)
    this.cb := lambda() => k + 1;
  end constructor;
end H;
public record R(F: Fn, n: int);

public class Program
  static method Fr(k: int): R
    return new R(lambda() => k, k);
  end Fr;

  public static method Main(): int
    var t := 0;
    var h := new H(3);
    for var i in 0 ..< 200 do
      var r := Program.Fr(i);
      t := t + r.F();
      r := new R(h.cb, 1);
      t := t + r.F();
    end for;
    t := t + h.cb();
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
