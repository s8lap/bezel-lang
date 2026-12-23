//! case: s2_8_3_9988
//! doc: spec
//! section: 2.8.3
//! title: is Guid and is TimeSpan in a library recognize values boxed by the importer
//! rule: match identically regardless of which artifact produced the value or performs the test
//! cites: 2.8.3, 12.7
//! expect: run
//! output: True\nTrue\nTrue
//! issue: 11112
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: the boxed Guid, TimeSpan and int have the one program-wide identity of each type.
module Conf;
import Lib;
import System;
public class Program
  public static method Main(): int
    var o: Object := Guid.Empty;
    Console.WriteLine(H.Is(o));
    var t: Object := TimeSpan.Zero;
    Console.WriteLine(H.IsD(t));
    var i: Object := 5;
    Console.WriteLine(H.IsI(i));
    return 0;
  end Main;
end Program;
