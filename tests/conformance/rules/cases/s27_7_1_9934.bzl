//! case: s27_7_1_9934
//! doc: spec
//! section: 27.7.1
//! title: a type-qualified getter through a subclass of a generic base equals the base instantiation's getter
//! rule: A lambda never equals a method reference, and property references follow the method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6, 14.1
//! expect: run
//! stdout: True
//! notes: Harvested from the #9916 review (r43-rev-c305-9916, probe p2_equal, first leg). IntBox inherits
//!   Size from Box<int> without redeclaring it, so IntBox.Size and Box<int>.Size name one getter at one
//!   instantiation; neither captures a receiver, so they are equal. Trace: the one comparison is true.
//!   Green on staging (fix #9916).
module Conf;

public class Box<T>
  public property Size: int => 7;
end Box;

public class IntBox: Box<int>
end IntBox;

public class Program
  public static method Main()
    var a: (IntBox) -> int := IntBox.Size;
    var b: (IntBox) -> int := Box<int>.Size;
    Console.WriteLine(a = b);
  end Main;
end Program;
