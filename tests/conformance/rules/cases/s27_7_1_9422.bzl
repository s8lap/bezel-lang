//! case: s27_7_1_9422
//! doc: spec
//! section: 27.7.1
//! title: string.Length equals string.Length, and DateTime.Year does not equal DateTime.Month
//! rule: property references follow the method-reference rule (the getter is the method)
//! cites: 27.7.1, 27.6
//! expect: run
//! output: True
//!   True
//!   False
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe e12). Output lines: two
//!   string.Length references equal (True); two DateTime.Year references equal (True);
//!   DateTime.Year against DateTime.Month (False: a different property). Green on staging (fix
//!   #9811, the equality half, second commit).
module Conf;
public class Program
  public static method Main(): int
    var s1 := string.Length;
    var s2 := string.Length;
    var d1 := DateTime.Year;
    var d2 := DateTime.Year;
    var m1 := DateTime.Month;
    Console.WriteLine(s1 = s2);
    Console.WriteLine(d1 = d2);
    Console.WriteLine(d1 = m1);
    return 0;
  end Main;
end Program;
