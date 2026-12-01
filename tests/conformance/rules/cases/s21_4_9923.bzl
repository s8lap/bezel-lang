//! case: s21_4_9923
//! doc: spec
//! section: 21.4
//! title: an Object-annotated for variable over uint elements holds a boxed uint
//! rule: any type to `Object`: reference types (classes including the heap arrays, interfaces,
//!   `string`, function types) directly; value types (primitives, records, enums, choices,
//!   non-owning inline arrays, the unit type) by boxing
//! cites: 21.4, 5.1, 8.6
//! expect: run
//! output: True
//!   4000000000
//! issue: 9987
//! notes: The annotation Object is convertible from the uint element by boxing (5.1, 8.6), so the
//!   variable holds a box whose payload is the uint: x is uint is true and the box renders as the
//!   payload (8.5). Pinned by #9987, where the variable was not boxed and printed System.Object.
module Conf;
// trace: the element 4000000000u is boxed at the Object annotation (5.1, 8.6)
// trace: x is uint tests the box payload: True; the box renders as its payload: 4000000000

public class Program
  public static method Main()
    var a := new Array<uint>();
    a.Add(4000000000u);
    for var x: Object in a do
      Console.WriteLine(x is uint);
      Console.WriteLine(x);
    end;
  end Main;
end Program;
