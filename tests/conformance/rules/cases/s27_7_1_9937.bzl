//! case: s27_7_1_9937
//! doc: spec
//! section: 27.7.1
//! title: a type-qualified getter spelled through a type alias equals the one spelled through the class
//! rule: A lambda never equals a method reference, and property references follow the method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6, 14.1
//! expect: run
//! stdout: True
//! notes: Harvested from the #9916 review (r43-rev-c305-9916, probe p2_equal, alias leg). IB names IntBox,
//!   so IB.Size and IntBox.Size denote one getter and capture no receiver. Trace: one comparison, true.
//!   Green on the base as well (the alias leg was the only equal leg the base got right).
module Conf;

public class Box<T>
  public property Size: int => 7;
end Box;

public class IntBox: Box<int>
end IntBox;

type IB := IntBox;

public class Program
  public static method Main()
    var a: (IntBox) -> int := IntBox.Size;
    var h: (IntBox) -> int := IB.Size;
    Console.WriteLine(h = a);
  end Main;
end Program;
