//! case: s5_1_9998
//! doc: spec
//! section: 5.1
//! title: uint converts to long? at an argument of an optional parameter
//! rule: `S` converts to `T?` via `S → T → T?`, so an `int` is admissible where a
//!   `long?` is expected.
//! cites: 7.2
//! expect: run
//! stdout: 4000000000
//! notes: r49-11098 cand5_1_0055
module Conf;
import System;
public class P
  public static method F(k: int, p: long? := null): long?
    return p;
  end F;
  public static method Main(): int
    var x: uint := 4000000000u;
    var r := P.F(1, p := x);
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
