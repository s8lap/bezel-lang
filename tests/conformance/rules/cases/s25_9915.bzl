//! case: s25_9915
//! doc: spec
//! section: 25
//! title: a receiver method calling `this - o` whose operator stores the receiver leaves the stored copy valid
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25, 28.3
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9587 review (r43-rev-m248-9587, probe e6_receiver (escape
//!   direction)). User-defined operators on a record whose operands are read through `operator`
//!   chains; the oracle is the printed total and no crash. Diff returns 5-5 = 0 and the operator
//!   stored `a` (the receiver copy, length 5): 0 + 5 = 5 per iteration, 1000.
module Conf;

public record Tag(n: string)
  public static method operator -(a: Tag, b: Tag): int
    Store.The.Set(a);
    return a.n.Length - b.n.Length;
  end operator -;
  public method Diff(o: Tag): int => this - o;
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
        total := total + s.Diff(t);
      end;
      total := total + Store.The.ReadF();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
