//! case: s27_7_1_9936
//! doc: spec
//! section: 27.7.1
//! title: type-qualified getters through a two-level chain over a generic base are all equal
//! rule: A lambda never equals a method reference, and property references follow the method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6, 14.1
//! expect: run
//! output: True
//!   True
//! notes: Harvested from the #9916 review (r43-rev-c305-9916, probe p2_equal, third leg). IntMid2 derives
//!   from IntMid, which derives from Mid<int>, which derives from Box<int>: IntMid2.Size, Box<int>.Size and
//!   Mid<int>.Size are one getter. Trace: e = f is true, f = g is true. Green on staging.
module Conf;

public class Box<T>
  public property Size: int => 7;
end Box;

public class Mid<T>: Box<T>
end Mid;

public class IntMid: Mid<int>
end IntMid;

public class IntMid2: IntMid
end IntMid2;

public class Program
  public static method Main()
    var e: (IntMid2) -> int := IntMid2.Size;
    var f: (IntMid2) -> int := Box<int>.Size;
    var g: (IntMid2) -> int := Mid<int>.Size;
    Console.WriteLine(e = f);
    Console.WriteLine(f = g);
  end Main;
end Program;
