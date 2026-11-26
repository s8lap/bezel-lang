//! case: s9_5_9912
//! doc: spec
//! section: 9.5
//! title: a with over this inside a record method replaces the named field and keeps the other
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 9.5, 9.1
//! expect: run
//! output: 1
//!   7
//! notes: Harvested from the #9466 review (r43-rev-m189-9466, probe a_this). Admitting twin of the
//!   primitive-source rejects: a genuine record source still gets an ordinary with.
module Conf;

import System;

public record P(A: int, B: int)
  public method WithB(b: int): P
    return this with(B := b);
  end WithB;
end P;

public class Program
  public static method Main(): int
    var q := new P(1, 2).WithB(7);
    Console.WriteLine(q.A.ToString());
    Console.WriteLine(q.B.ToString());
    return 0;
  end Main;
end Program;
