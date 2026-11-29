//! case: s27_7_1_9423
//! doc: spec
//! section: 27.7.1
//! title: two string.Length references at Object compare equal; string.Length and StringBuilder.Length do not
//! rule: property references follow the method-reference rule (the getter is the method)
//! cites: 27.7.1, 27.6
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe e14). Boxed to Object, the two
//!   string.Length references are equal (True) and string.Length against StringBuilder.Length is
//!   not (False: a different method on a different type). Green on staging (fix #9811, the
//!   equality half, second commit).
module Conf;
public class Program
  public static method Main(): int
    var o1: Object := string.Length;
    var o2: Object := StringBuilder.Length;
    var o3: Object := string.Length;
    Console.WriteLine(o1 = o3);
    Console.WriteLine(o1 = o2);
    return 0;
  end Main;
end Program;
