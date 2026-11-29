//! case: s27_7_1_9421
//! doc: spec
//! section: 27.7.1
//! title: a property reference never equals a lambda that reads the same property
//! rule: A lambda never equals a method reference, and property references follow the
//!   method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6
//! expect: run
//! output: False
//!   True
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe e11). The lambda equals only
//!   itself (the first line compares it with the property reference; the second compares the
//!   lambda with itself). Green on staging (fix #9811, the equality half, second commit).
module Conf;
public class Box
  public property Size: int => 7;
end Box;
public class Program
  public static method Main(): int
    var a: (Box) -> int := Box.Size;
    var l: (Box) -> int := lambda(x: Box) => x.Size;
    Console.WriteLine(a = l);
    Console.WriteLine(l = l);
    return 0;
  end Main;
end Program;
