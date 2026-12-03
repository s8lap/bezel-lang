//! case: s21_1_7901
//! doc: spec
//! section: 21.1
//! title: a runtime const local forwarding a record that carries a function value is admitted and returned
//! rule: Admitted: value-typed expressions (records included
//! cites: 21.1, 28.9
//! expect: run
//! stdout: 19900
module Conf;

import System;

type Fn := () -> int;

public class H
  public cb: Fn;
  public constructor(k: int)
    this.cb := lambda() => k + 1;
  end constructor;
end H;
record R(f: Fn, n: int);

public class Program
  static method MkBor(k: int): R
    var hx := new H(k);
    return new R(hx.cb, k);
  end MkBor;

  static method Wrap(k: int): R
    const x := Program.MkBor(k);
    return x;
  end Wrap;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Wrap(i);
      t := t + r.n;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
