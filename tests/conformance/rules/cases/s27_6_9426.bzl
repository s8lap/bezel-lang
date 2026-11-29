//! case: s27_6_9426
//! doc: spec
//! section: 27.6
//! title: a type-qualified instance property reference in a function-typed local is called with a receiver
//! rule: A property reference produces the getter; its type is `(Receiver) -> PropertyType` for
//!   instance properties
//! cites: 27.6, 27.7
//! expect: run
//! output: 7
//!   3
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probes r01/e11). Box.Size forms (Box)
//!   -> int and Box.Width forms (Box) -> int; calling each with a receiver reads that property: 7
//!   and 3. Green on staging (fix #9811).
module Conf;
public class Box
  public property Size: int => 7;
  public property Width: int => 3;
  public constructor() end constructor;
end Box;
public class Program
  public static method Main(): int
    using var b := new Box();
    var f: (Box) -> int := Box.Size;
    var g: (Box) -> int := Box.Width;
    Console.WriteLine(f(b));
    Console.WriteLine(g(b));
    return 0;
  end Main;
end Program;
