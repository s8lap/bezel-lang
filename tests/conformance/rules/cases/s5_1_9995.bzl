//! case: s5_1_9995
//! doc: spec
//! section: 5.1
//! title: uint converts to long? at a field write
//! rule: `S` converts to `T?` via `S → T → T?`, so an `int` is admissible where a
//!   `long?` is expected.
//! cites: 7.2
//! expect: run
//! stdout: 4000000000
//! notes: r49-11098 cand5_1_0030
module Conf;
import System;
public class K
  public A: long?;
end K;
public class P
  public static method Main(): int
    var x: uint := 4000000000u;
    var o := new K();
    o.A := x;
    var r := o.A;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
