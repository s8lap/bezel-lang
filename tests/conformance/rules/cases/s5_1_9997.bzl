//! case: s5_1_9997
//! doc: spec
//! section: 5.1
//! title: uint? converts to long? at a ??= write
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a
//!   present value converts by the underlying conversion, `null` converts to
//!   `null`
//! cites: 7.2
//! expect: run
//! stdout: 4000000000
//! notes: r49-11098 cand5_1_0041
module Conf;
import System;
public class P
  public static method Main(): int
    var x: uint? := 4000000000u;
    var r: long? := null;
    r ??= x;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
