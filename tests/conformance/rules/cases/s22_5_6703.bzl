//! case: s22_5_6703
//! doc: spec
//! section: 22.5
//! title: a class bound on T does not make a concrete primitive default
//!   legal at a T parameter
//! rule: A default-value expression must be type-compatible with the
//!   parameter's declared type
//! cites: 5.1, 22.5, 22.10, 14.2
//! expect: reject
//! diagnostic: default value
//! issue: 10470
//! notes: Harvested from the rev-m32 review (#10470). One error site; the
//!   accepting twin differs only at that site.
module Conf;
public class Box<T>(x: T, z: T := 5) where T: class
end Box;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
