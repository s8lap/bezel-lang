//! case: s5_1_5014
//! doc: spec
//! section: 5.1
//! title: ulong converts to decimal? at a Dictionary literal value
//! rule: The two rules compose through at most one `?` on each side (§7.10) … `S`
//!   converts to `T?` via `S → T → T?`, so an `int` is admissible where a `long?`
//!   is expected.
//! cites: 5.1
//! expect: run
//! stdout: 18000000000000000000
//! notes: the Dictionary literal-value position of the matrix; r49-11098
//!     corpus-candidates/cand5_1_0018.bzl.
module Conf;
import System;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var x: ulong := 18000000000000000000UL;
    var d: Dictionary<int, decimal?> := [1: x];
    var r := d[1];
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
