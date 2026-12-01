//! case: s23_1_0008
//! doc: spec
//! section: 23.1
//! title: a user auto-property named IsEmpty stays assignable
//! rule: The compiler generates the backing field, and every assignment to an auto-property stores into it
//! cites: 23.1, 4.14
//! expect: run
//! stdout: True
//! notes: Over-rejection control for the #9465 fix (rev-m05m08, probe a03_user_type_isempty_writable): the
//!   rejection is of the stdlib views' expression-bodied IsEmpty, not of the member name. The user class
//!   declares `IsEmpty` as an auto-property (read-write), so `b.IsEmpty := true` stores into the backing
//!   field and the read gives True.
module Conf;

public class Bag
  public property IsEmpty: bool;
end Bag;

public class Program
  public static method Main()
    var b := new Bag();
    b.IsEmpty := true;
    Console.WriteLine(b.IsEmpty);
  end Main;
end Program;
