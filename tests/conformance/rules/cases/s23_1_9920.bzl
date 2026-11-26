//! case: s23_1_9920
//! doc: spec
//! section: 23.1
//! title: a user class property named Length is assignable, plainly and compound
//! rule: A `readonly` auto-property may be assigned only in a field initializer or in a
//!   constructor
//! cites: 23.1, 6.6
//! expect: run
//! stdout: 13
//! issue: 9271
module Conf;

public class Box
  public property Length: int := 1;
end Box;

public class Prop
  public property Length: int;
end Prop;

public class Program
  public static method Main()
    using var b := new Box();
    b.Length := 5;
    using var p := new Prop();
    p.Length := 7;
    p.Length += 1;
    Console.WriteLine(b.Length + p.Length);
  end Main;
end Program;
