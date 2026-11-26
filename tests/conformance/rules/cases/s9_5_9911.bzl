//! case: s9_5_9911
//! doc: spec
//! section: 9.5
//! title: a chained with over a freshly constructed record replaces each named field in turn
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 9.5, 9.1
//! expect: run
//! output: 4
//!   9
//! notes: Harvested from the #9466 review (r43-rev-m189-9466, probe a_chain). Admitting twin of the
//!   primitive-source rejects: a genuine record source still gets an ordinary with.
module Conf;

import System;

public record P(A: int, B: int);

public class Program
  public static method Main(): int
    var q := (new P(1, 2) with(B := 9)) with(A := 4);
    Console.WriteLine(q.A.ToString());
    Console.WriteLine(q.B.ToString());
    return 0;
  end Main;
end Program;
