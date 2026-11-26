//! case: s27_6_9941
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a choice from a field, call result or record component copies it
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2, 9.4
//! expect: run
//! output: 11
//!   4
//!   5
//! notes: Harvested from the #9363 review (r43-rev-m168-9363, p03_field_array_call_result). Trace: FromField
//!   forms `b.sh.Size` over Circle(11), then overwrites the field with Circle(99); the copy still answers
//!   11. FromCall forms `Mk().Size` over a temporary Named("four"), 4. FromRec forms `r.s.Size` over
//!   Circle(5) and then builds a with-copy of `r` holding Circle(500); the reference still answers 5.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Box
  public sh: Shape := Shape.Circle(11);
end Box;

public record Rec(s: Shape, k: int);

public class Program
  private static method Mk(): Shape => Shape.Named("four");

  private static method FromField(): int
    using var b := new Box();
    var f: () -> int := b.sh.Size;
    b.sh := Shape.Circle(99);
    return f();
  end FromField;

  private static method FromCall(): () -> int
    return Mk().Size;
  end FromCall;

  private static method FromRec(): () -> int
    var r := new Rec(Shape.Circle(5), 1);
    var f: () -> int := r.s.Size;
    var r2 := r with(s := Shape.Circle(500));
    return f;
  end FromRec;

  public static method Main()
    Console.WriteLine(FromField());
    Console.WriteLine(FromCall()());
    Console.WriteLine(FromRec()());
  end Main;
end Program;
