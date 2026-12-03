//! case: s28_9_7911
//! doc: spec
//! section: 28.9
//! title: a choice built inside an instance method carries a lambda over this and calls it through a case
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 27.5
//! expect: run
//! stdout: 20100
module Conf;

import System;

type Fn := () -> int;

choice Ch
  A(f: Fn),
  B;
end Ch;

public class Program
  public x: int;

  public method Run(k: int): int
    this.x := k;
    var c := Ch.A(lambda() => this.x + 1);
    case c of A(var f) => return f();, B => return 0; end case;
  end Run;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      t := t + p.Run(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
