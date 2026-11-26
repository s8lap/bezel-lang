//! case: s9_5_9913
//! doc: spec
//! section: 9.5
//! title: a with over a property read and over a call result replaces the named field
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 9.5, 9.1
//! expect: run
//! output: 8
//!   0
//! notes: Harvested from the #9466 review (r43-rev-m189-9466, probe a_prop_source). Admitting twin of the
//!   primitive-source rejects: a genuine record source still gets an ordinary with.
module Conf;

import System;

public record P(A: int, B: int);

public class Holder
  public property Cur: P := new P(1, 2);
end Holder;

public class Program
  public static method Get(): P
    return new P(3, 4);
  end Get;
  public static method Main(): int
    var h := new Holder();
    var q := h.Cur with(B := 8);
    var z := Get() with(A := 0);
    Console.WriteLine(q.B.ToString());
    Console.WriteLine(z.A.ToString());
    return 0;
  end Main;
end Program;
