//! case: s22_5_8801
//! doc: spec
//! section: 22.5
//! title: a nullable type-parameter parameter admits a null default
//! rule: A default-value expression must be type-compatible with the
//!   parameter's declared type
//! cites: 22.5, 5.1
//! expect: run
//! output: 1
//!   2
//! issue: 8687
//! notes: Harvested from the rev-m14 review (corpus-candidates, c02).
//!   Admitting twin of the rejected int default at a bare type-parameter
//!   parameter.
module Conf;
// trace: z has type T? and null converts to T?. H.F(7) omits z, so z = null and F returns 1; H.F("s", "t") supplies z = "t", which is not null, and F returns 2. Output lines: 1, 2.

public class H
  public static method F<T>(x: T, z: T? := null): int where T: notnull
    if z = null then
      return 1;
    end if;
    return 2;
  end F;
  public static method Main()
    Console.WriteLine(H.F(7).ToString());
    Console.WriteLine(H.F("s", "t").ToString());
  end Main;
end H;
