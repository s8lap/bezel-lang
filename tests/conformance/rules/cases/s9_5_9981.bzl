//! case: s9_5_9981
//! doc: spec
//! section: 9.5
//! title: a chained with over JsonOptions replaces the named components and keeps the rest
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged.
//! cites: 9.5, 9.1
//! expect: run
//! stdout: 2,4,8True
//! notes: Harvested from the #9445 review (r43-rev-m175-9445, probe p3b). `JsonOptions` is a stdlib positional
//!   record (stdlib 2.14). o keeps IndentWidth 2; p replaces two components (4, true); q replaces
//!   IndentWidth again (8) and keeps `Indented`. Prints 2,4,8 then True (bool renders True, 8.5).
module Conf;
import System.Serialization;

public class Program
  public static method Main(): int
    var o := new JsonOptions(false, 2, false, false, 64);
    var p := o with(IndentWidth := 4, Indented := true);
    var q := p with(IndentWidth := 8);
    Console.WriteLine(o.IndentWidth.ToString() + "," + p.IndentWidth.ToString() + "," + q.IndentWidth.ToString() + p.Indented.ToString());
    return 0;
  end Main;
end Program;
