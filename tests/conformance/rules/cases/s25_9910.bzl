//! case: s25_9910
//! doc: spec
//! section: 25
//! title: a record operator chain that only reads its operands computes the expected total
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25, 28.3
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9587 review (r43-rev-m248-9587, probe transitive_op_ro).
//!   User-defined operators on a record whose operands are read through `operator` chains; the
//!   oracle is the printed total and no crash. s+t = (s-t)+1 with equal lengths 5 and 5: 1 per
//!   iteration; the Holder and Store reads add 0: 200.
module Conf;

public record Tag(n: string)
  public static method operator -(a: Tag, b: Tag): int => a.n.Length - b.n.Length;
  public static method operator +(a: Tag, b: Tag): int => (a - b) + 1;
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
        var t := new Tag("q" + (i + 2000).ToString());
        total := total + (s + t);
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
