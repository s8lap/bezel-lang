//! case: s28_9_7909
//! doc: spec
//! section: 28.9
//! title: a with-copy taken through a record local copy reads the replaced and the kept function field
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9
//! expect: run
//! stdout: 21500
module Conf;

import System;

type Fn := () -> int;

public record R2(F: Fn, G: Fn, n: int);

public class Program
  static method W3(k: int): R2
    var L := new R2(lambda() => k, lambda() => k + 1, 0);
    var M := L;
    return M with (F := lambda() => 7);
  end W3;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.W3(i);
      t := t + r.G() + r.F();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
