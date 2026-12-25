//! case: s5_1_6603
//! doc: spec
//! section: 5.1
//! title: a value type converts to Object by boxing
//! rule: any type to `Object`: reference types (classes including the
//!   heap arrays, interfaces, `string`, function types) directly;
//!   value types (primitives, records, enums, choices, non-owning
//!   inline arrays, the unit type) by boxing ([§8.6](#sec-boxing))
//!   — move-only owning inline arrays excluded, since they cannot
//!   be boxed ([§8.6](#sec-boxing)), and so are owning choices
//! cites: 5.1, 8.6
//! expect: run
//! stdout: ok
module Conf;
// trace: [3]int is a non-owning inline array, a value type; it converts to Object by boxing, so the assignment is admitted and the program prints ok.

public class Program
  public static method Main()
    var ia: [3]int := [1, 2, 3];
    var o: Object := ia;
    Console.WriteLine("ok");
  end Main;
end Program;
