//! case: s5_1_0027
//! doc: spec
//! section: 5.1
//! title: uint? converts to long? at a return of an async method
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a
//!   present value converts by the underlying conversion, `null` converts to
//!   `null`
//! cites: 7.2
//! expect: run
//! stdout: 4000000000
//! issue: 11153
//! notes: r49-11098 cand5_1_0059
module Conf;
import System;
import System.Threading;
import System.Threading.Tasks;
public class P
  public static async method F(p: uint?): Task<long?>
    return p;
  end F;
  public static async method Main(): Task<int>
    var x: uint? := 4000000000u;
    var r := await P.F(x);
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
