//! case: s28_11_2161
//! doc: spec
//! section: 28.11
//! title: a box minted for Add's argument into an Array<Object> is held by its slot
//! rule: A borrow slot whose occupant is runtime-managed — a box, or a `string`, `Type` or function
//!   value at an `Object` or interface element type … — holds that occupant as a shared-reference slot
//!   does: the store holds it; every member that removes the occupant without returning it …
//!   releases that hold
//! cites: 8.6, 28.9
//! expect: run
//! stdout: 19900
//! issue: 9219
module Conf;

public class Program
  public static method Main()
    var a := new Array<Object>();
    for var i in 0..<200 do
      a.Add(i);
    end for;
    var sum := 0;
    for var o in a do
      sum += (o as int) ?? 0;
    end for;
    Console.WriteLine(sum);
  end Main;
end Program;
