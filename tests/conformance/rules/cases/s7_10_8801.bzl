//! case: s7_10_8801
//! doc: spec
//! section: 7.10
//! title: a T? field in a generic class takes a null initializer
//! rule: `T?` always means "the nullable form of T," regardless of
//!   constraint.
//! cites: 7.10, 22.8
//! expect: run
//! stdout: True
//! issue: 10453
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m24_admit_field_null_nullable).
module Conf;
// trace: V has the nullable form of T, so null is admitted as its initializer. At T := int, V is int? and holds null; b.V = null is true, rendered True.

public class Box<T>
  public V: T? := null;
end Box;
public class Program
  public static method Main()
    var b := new Box<int>();
    Console.WriteLine(b.V = null);
  end Main;
end Program;
