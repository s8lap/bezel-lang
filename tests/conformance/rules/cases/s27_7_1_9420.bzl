//! case: s27_7_1_9420
//! doc: spec
//! section: 27.7.1
//! title: two references to one instance property compare equal and hash alike; another property does not
//! rule: property references follow the method-reference rule (the getter is the method)
//! cites: 27.7.1, 27.6
//! expect: run
//! output: True
//!   True
//!   False
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe e11). Output lines: Box.Size =
//!   Box.Size (True), their hash codes agree (True, 27.7.1: any two references the equality makes
//!   equal hash alike), and Box.Size = Box.Width (False: a different method). Green on staging
//!   (fix #9811, the equality half, second commit).
module Conf;
public class Box
  public property Size: int => 7;
  public property Width: int => 3;
end Box;
public class Program
  public static method Main(): int
    var a: (Box) -> int := Box.Size;
    var b: (Box) -> int := Box.Size;
    var w: (Box) -> int := Box.Width;
    Console.WriteLine(a = b);
    Console.WriteLine(a.GetHashCode() = b.GetHashCode());
    Console.WriteLine(a = w);
    return 0;
  end Main;
end Program;
