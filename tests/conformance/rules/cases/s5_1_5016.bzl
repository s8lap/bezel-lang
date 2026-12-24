//! case: s5_1_5016
//! doc: spec
//! section: 5.1
//! title: uint? converts to long? at an argument
//! rule: Each implicit conversion of this section also lifts to the nullable
//!   forms: `S?` implicitly converts to `T?` whenever `S` implicitly converts to
//!   `T` — a present value converts by the underlying conversion, `null`
//!   converts to `null` (`int?` → `long?`); constant narrowing (above)
//!   participates for a present constant value.
//! cites: 5.1
//! expect: run
//! stdout: 4000000000
//! notes: the plain-argument position of the matrix; r49-11098
//!     corpus-candidates/cand5_1_0046.bzl.
module Conf;
import System;
public class Program
  public static method F(p: long?): long?
    return p;
  end F;
  public static method Main(): int
    var x: uint? := 4000000000u;
    var r := Program.F(x);
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
