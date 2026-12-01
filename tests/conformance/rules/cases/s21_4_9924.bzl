//! case: s21_4_9924
//! doc: spec
//! section: 21.4
//! title: an Object-annotated for variable over enum and record elements of a LinkedList holds a
//!   box
//! rule: any type to `Object`: reference types (classes including the heap arrays, interfaces,
//!   `string`, function types) directly; value types (primitives, records, enums, choices,
//!   non-owning inline arrays, the unit type) by boxing
//! cites: 21.4, 5.1, 8.6
//! expect: run
//! output: True
//!   True
//!   Pt(X: 1, Y: 2)
//! issue: 9987
//! notes: Enums and records are value types that convert to Object by boxing (5.1, 8.6): the
//!   variable's payload keeps its own type (is Color, is Pt) and the record's box renders as the
//!   record (8.5).
module Conf;
// trace: the Color.Green element is boxed: x is Color is True
// trace: the Pt(1, 2) element is boxed: x is Pt is True and the box renders as Pt(X: 1, Y: 2) (8.5)

public enum Color Red, Green, Blue; end Color;
public record Pt(X: int, Y: int);

public class Program
  public static method Main()
    var l := new LinkedList<Color>();
    l.AddLast(Color.Green);
    for var x: Object in l do
      Console.WriteLine(x is Color);
    end;
    var p := new LinkedList<Pt>();
    p.AddLast(new Pt(1, 2));
    for var x: Object in p do
      Console.WriteLine(x is Pt);
      Console.WriteLine(x);
    end;
  end Main;
end Program;
