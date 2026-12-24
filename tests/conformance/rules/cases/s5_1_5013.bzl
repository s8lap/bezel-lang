//! case: s5_1_5013
//! doc: spec
//! section: 5.1
//! title: uint converts to long? at a Dictionary index write
//! rule: The two rules compose through at most one `?` on each side (§7.10) … `S`
//!   converts to `T?` via `S → T → T?`, so an `int` is admissible where a `long?`
//!   is expected.
//! cites: 5.1
//! expect: run
//! stdout: 4000000000
//! notes: the Dictionary index-write position of the matrix; r49-11098
//!     corpus-candidates/cand5_1_0015.bzl.
module Conf;
import System;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var x: uint := 4000000000u;
    var d := new Dictionary<int, long?>();
    d[1] := x;
    var r := d[1];
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
