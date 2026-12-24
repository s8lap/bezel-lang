//! case: s5_1_5015
//! doc: spec
//! section: 5.1
//! title: a null int? converts to long? at a field write
//! rule: Each implicit conversion of this section also lifts to the nullable
//!   forms: `S?` implicitly converts to `T?` whenever `S` implicitly converts to
//!   `T` — a present value converts by the underlying conversion, `null`
//!   converts to `null` (`int?` → `long?`); constant narrowing (above)
//!   participates for a present constant value.
//! cites: 5.1
//! expect: run
//! stdout: null
//! notes: the field-write position of the matrix; r49-11098
//!     corpus-candidates/cand5_1_0027.bzl.
module Conf;
import System;
public class Holder
  public A: long?;
end Holder;
public class Program
  public static method Main(): int
    var x: int? := null;
    var o := new Holder();
    o.A := x;
    var r := o.A;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
