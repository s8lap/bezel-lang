//! case: s28_9_7910
//! doc: spec
//! section: 28.9
//! title: choice values carrying capturing lambdas, one through a helper, are called through case bindings
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 27.5
//! expect: run
//! stdout: 80200
module Conf;

import System;

type Fn := () -> int;

public class H
  public cb: Fn;
  public constructor(k: int)
    this.cb := lambda() => k + 1;
  end constructor;
end H;

choice Ch
  A(f: Fn),
  B;
end Ch;

public class Program
  static method CF(k: int): Ch
    return Ch.A(lambda() => k);
  end CF;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var h := new H(i);
      var m := i;
      var c1 := Ch.A(lambda() => h.cb());
      m := m + 1;
      var c2 := Ch.A(lambda() => m);
      var c3 := Program.CF(i);
      case c1 of A(var f) => t := t + f();, B => t := t + 0; end case;
      case c2 of A(var f) => t := t + f();, B => t := t + 0; end case;
      case c3 of A(var f) => t := t + f();, B => t := t + 0; end case;
      t := t + h.cb();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
