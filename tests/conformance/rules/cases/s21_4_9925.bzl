//! case: s21_4_9925
//! doc: spec
//! section: 21.4
//! title: an Object-annotated for variable over a uint range holds a boxed uint
//! rule: any type to `Object`: reference types (classes including the heap arrays, interfaces,
//!   `string`, function types) directly; value types (primitives, records, enums, choices,
//!   non-owning inline arrays, the unit type) by boxing
//! cites: 21.4, 5.1, 8.6
//! expect: run
//! output: True
//!   4000000000
//!   True
//!   4000000001
//! issue: 9987
//! notes: The elements of a Range<uint> are uint (16.3); each is boxed at the Object annotation, so
//!   the payload keeps its type and its value.
module Conf;
// trace: the range 4000000000u..4000000001u has the two uint elements 4000000000 and 4000000001 (inclusive)
// trace: each is boxed: x is uint True, then its payload renders

public class Program
  public static method Main()
    for var x: Object in 4000000000u..4000000001u do
      Console.WriteLine(x is uint);
      Console.WriteLine(x);
    end;
  end Main;
end Program;
