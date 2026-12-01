//! case: s21_4_9927
//! doc: spec
//! section: 21.4
//! title: an Object-annotated for variable over the Values and Keys views of a Dictionary holds
//!   boxes
//! rule: any type to `Object`: reference types (classes including the heap arrays, interfaces,
//!   `string`, function types) directly; value types (primitives, records, enums, choices,
//!   non-owning inline arrays, the unit type) by boxing
//! cites: 21.4, 5.1, 8.6
//! expect: run
//! output: True
//!   20000000000
//!   True
//!   1
//! notes: The element of d.Values is the long value and of d.Keys the int key (stdlib 4.8), each
//!   boxed at the Object annotation (5.1, 8.6). Companion control to the #10016 review: the
//!   entry-iteration form (the DictionaryEntry itself under an Object annotation) is the separate
//!   gap #10017 and is not asserted here.
module Conf;
// trace: d holds 1 -> 20000000000L; d.Values yields the long 20000000000, boxed: x is long True, payload 20000000000
// trace: d.Keys yields the int 1, boxed: x is int True, payload 1

public class Program
  public static method Main()
    var d := new Dictionary<int, long>();
    d.Add(1, 20000000000L);
    for var x: Object in d.Values do
      Console.WriteLine(x is long);
      Console.WriteLine(x);
    end;
    for var x: Object in d.Keys do
      Console.WriteLine(x is int);
      Console.WriteLine(x);
    end;
  end Main;
end Program;
