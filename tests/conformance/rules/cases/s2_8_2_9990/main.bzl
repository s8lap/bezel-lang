//! case: s2_8_2_9990
//! doc: spec
//! section: 2.8.2
//! title: a private field of an internal record type does not corrupt the importer's object layout
//! rule: It must be sufficient for a consumer, given only the artifact
//! cites: 2.8.2, 2.8.3
//! expect: run
//! output: 77
//! issue: 11111
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: the field _g is private and Foo internal; h.Z is the public field set to 77.
module Conf;
import Lib;
import System;
public class Program
  public static method Main(): int
    using var h := new H();
    Console.WriteLine(h.Z);
    return 0;
  end Main;
end Program;
