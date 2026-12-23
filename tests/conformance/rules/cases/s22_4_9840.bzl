//! case: s22_4_9840
//! doc: spec
//! section: 22.4
//! title: an inline out var of a call through a function value has the out slot type of the function type
//! rule: `out var name` declares a new variable inline. Its type is inferred from the
//!   method's `out` parameter declaration
//! cites: 27.1
//! expect: run
//! stdout: 10000000007
//! notes: rv-11050 corpus-candidates/funcvalue_out_long
module Conf;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var f: (int, out long) -> bool := lambda(n: int, out x: long): bool => do x := 10000000000L + long(n); return true; end; if f(7, out var r) then Console.WriteLine(r); end;
    return 0;
  end Main;
end Program;
