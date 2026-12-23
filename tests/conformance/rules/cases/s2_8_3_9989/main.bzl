//! case: s2_8_3_9989
//! doc: spec
//! section: 2.8.3
//! title: an imported built-in Guid does not convert to the importer's own record Guid
//! rule: A type is identified program-wide by its declaring module name
//! cites: 2.8.3, 5.1
//! expect: reject
//! diagnostic: Guid
//! issue: 11110
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: the importer's Guid and the built-in are two types; no conversion joins them.
module Conf;
import Lib;
import System;
public record Guid(X: int, Name: string);
public class Program
  public static method Main(): int
    var u: Guid := H.Make();
    Console.WriteLine(u.X);
    return 0;
  end Main;
end Program;
