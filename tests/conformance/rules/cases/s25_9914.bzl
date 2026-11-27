//! case: s25_9914
//! doc: spec
//! section: 25
//! title: an operator body that captures its borrowed operand in a stored lambda leaves the capture valid
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25, 27.5
//! expect: run
//! stdout: 2200
//! notes: Harvested from the #9587 review (r43-rev-m248-9587, probe e3_capture_lambda
//!   (escape direction)). User-defined operators on a record whose operands are read through
//!   `operator` chains; the oracle is the printed total and no crash. `-` stores lambda() =>
//!   a.n.Length in a static Box and returns b.n.Length (5); `+` adds 1 (6); Fn.f() later reads a
//!   (5): 11 per iteration, 2200.
module Conf;

public record Tag(n: string)
  public static method operator -(a: Tag, b: Tag): int
    Store.Fn.f := lambda() => a.n.Length;
    return b.n.Length;
  end operator -;
  public static method operator +(a: Tag, b: Tag): int => (a - b) + 1;
end Tag;
public class Holder
  public _f: Tag := new Tag("");
  public method ReadF(): int => _f.n.Length;
  public method Set(t: Tag) => _f := t;
end Holder;
public class Store
  public static readonly The: Holder := new Holder();
  public static readonly Fn: Box := new Box();
end Store;
public class Box
  public f: () -> int := lambda() => 0;
end Box;
public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := new Tag("p" + (i + 1000).ToString());
        var t := new Tag("q" + (i + 2000).ToString());
        total := total + (s + t);
      end;
      total := total + Store.Fn.f();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
