//! case: s2_8_3_9990
//! doc: spec
//! section: 2.8.3
//! title: an imported built-in Guid stays built-in when the importer imports another public Guid
//! rule: A type is identified program-wide by its declaring module name
//! cites: 2.8.3
//! expect: run
//! output: True\nTrue
//! issue: 11110
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: Make returns the built-in Guid; LibX declares an unrelated type of the same name. Check compares it with Guid.Empty, and ToString on it must be the built-in's.
module Conf;
import LibA;
import LibX;
import System;
public class Program
  public static method Main(): int
    var v := H.Make();
    Console.WriteLine(H.Check(v));
    Console.WriteLine(v.ToString() = H.Make().ToString());
    return 0;
  end Main;
end Program;
