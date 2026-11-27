//! case: s25_9907
//! doc: spec
//! section: 25
//! title: a read-only operator whose two operands are the same local returns the sum of both reads
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 2000
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe same_ro). `s + s` passes one
//!   local at both operand positions to a reading operator.
module Conf;

public record Tag(n: string)
  public static method operator +(a: Tag, b: Tag): int => a.n.Length + b.n.Length;
end Tag;

public class Holder
  public _f: Tag := new Tag("");
  public method ReadF(): int => _f.n.Length;
end Holder;
public class Store
  public static readonly The: Holder := new Holder();
  public static method ReadG(): int => The.ReadF();
end Store;
public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      using var h := new Holder();
      do
        var s := new Tag("p" + (i + 1000).ToString());
        total := total + (s + s);
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
