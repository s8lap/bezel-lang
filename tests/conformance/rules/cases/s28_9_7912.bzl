//! case: s28_9_7912
//! doc: spec
//! section: 28.9
//! title: a method group enters a record and a choice as a function value and is called through each
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9
//! expect: run
//! stdout: 21100
module Conf;

import System;

type Fn := () -> int;

public record R(F: Fn, n: int);

choice Ch
  A(f: Fn),
  B;
end Ch;

public class Program
  static method Plus(): int
    return 3;
  end Plus;

  static method FM(k: int): R
    return new R(Program.Plus, k);
  end FM;

  static method CM(): Ch
    return Ch.A(Program.Plus);
  end CM;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.FM(i);
      var c := Program.CM();
      t := t + r.F() + r.n;
      case c of A(var f) => t := t + f();, B => t := t + 0; end case;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
