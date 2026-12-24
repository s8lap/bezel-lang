//! case: s5_1_5018
//! doc: spec
//! section: 5.1
//! title: uint converts to long? at a choice payload
//! rule: The two rules compose through at most one `?` on each side (§7.10) … `S`
//!   converts to `T?` via `S → T → T?`, so an `int` is admissible where a `long?`
//!   is expected.
//! cites: 5.1, 35.3
//! expect: run
//! stdout: 4000000000
//! issue: 6164
//! notes: the choice-payload position of the matrix, red on the branch tip:
//!     the payload reads -294967296. r49-11098
//!     corpus-candidates/cand5_1_0064.bzl; #6164 (choice case
//!     construction does not apply the §5.1 widening to the payload).
module Conf;
import System;
public choice Q
  V(A: long?),
  N;
end Q;
public class Program
  public static method Main(): int
    var x: uint := 4000000000u;
    var o: Q := Q.V(x);
    var r: long? := null;
    case o of
      V(g) => r := g,
      N => r := null
    end case;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end Program;
