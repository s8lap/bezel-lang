//! case: s5_1_5017
//! doc: spec
//! section: 5.1
//! title: uint converts to long? at a yield return
//! rule: The two rules compose through at most one `?` on each side (§7.10) … `S`
//!   converts to `T?` via `S → T → T?`, so an `int` is admissible where a `long?`
//!   is expected.
//! cites: 5.1, 29.2
//! expect: run
//! stdout: 4000000000
//! issue: 11154
//! notes: the yield-return position of the matrix, red on the branch tip:
//!     the consumer reads -294967296. r49-11098
//!     corpus-candidates/cand5_1_0058.bzl; #11154 (`yield return` into
//!     `IEnumerable<long?>` loses the value and sign-extends a `uint`).
module Conf;
import System;
import System.Collections.Generic;
public class Program
  public static method F(p: uint): IEnumerable<long?>
    yield return p;
  end F;
  public static method Main(): int
    var x: uint := 4000000000u;
    var r: long? := null;
    for var q in Program.F(x) do r := q; end for;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
