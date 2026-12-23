//! case: s5_1_0028
//! doc: spec
//! section: 5.1
//! title: uint? converts to long? at a choice payload
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a
//!   present value converts by the underlying conversion, `null` converts to
//!   `null`
//! cites: 7.2
//! expect: run
//! stdout: 4000000000
//! issue: 6646
//! notes: r49-11098 cand5_1_0062
module Conf;
import System;
public choice Q V(A: long?), N; end Q;
public class P
  public static method Main(): int
    var x: uint? := 4000000000u;
    var o: Q := Q.V(x);
    var r: long? := null;
    case o of
      V(g) => r := g,
      N => r := null
    end case;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
