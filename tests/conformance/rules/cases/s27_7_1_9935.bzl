//! case: s27_7_1_9935
//! doc: spec
//! section: 27.7.1
//! title: a type-qualified getter through a generic middle class equals the root instantiation's getter
//! rule: A lambda never equals a method reference, and property references follow the method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6, 14.1
//! expect: run
//! stdout: True
//! notes: Harvested from the #9916 review (r43-rev-c305-9916, probe p2_equal, second leg). IntMid derives
//!   from Mid<int>, which derives from Box<T> at T := int, so Size is Box<int>'s getter reached through a
//!   generic intermediate; it equals Box<int>.Size. Trace: one comparison, true. Green on staging.
module Conf;

public class Box<T>
  public property Size: int => 7;
end Box;

public class Mid<T>: Box<T>
end Mid;

public class IntMid: Mid<int>
end IntMid;

public class Program
  public static method Main()
    var c: (IntMid) -> int := IntMid.Size;
    var d: (IntMid) -> int := Box<int>.Size;
    Console.WriteLine(c = d);
  end Main;
end Program;
