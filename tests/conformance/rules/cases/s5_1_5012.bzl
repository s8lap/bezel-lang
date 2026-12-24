//! case: s5_1_5012
//! doc: spec
//! section: 5.1
//! title: a null int? converts to long? at an Array index write
//! rule: Each implicit conversion of this section also lifts to the nullable
//!   forms: `S?` implicitly converts to `T?` whenever `S` implicitly converts to
//!   `T` — a present value converts by the underlying conversion, `null`
//!   converts to `null` (`int?` → `long?`); constant narrowing (above)
//!   participates for a present constant value.
//! cites: 5.1
//! expect: run
//! stdout: null
//! notes: the Array index-write position of the matrix; r49-11098
//!     corpus-candidates/cand5_1_0007.bzl.
module Conf;
import System;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var x: int? := null;
    var a: Array<long?> := [null];
    a[0] := x;
    var r := a[0];
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
