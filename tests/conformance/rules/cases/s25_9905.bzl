//! case: s25_9905
//! doc: spec
//! section: 25
//! title: a read-only operator over a record with a string payload returns the right count
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe readonly_len_int). The read-only
//!   twin of s25_9900: the operator only reads its operand, so the operand's caller-side release must
//!   still happen once and the value read must be intact.
module Conf;

public record Tag(n: string)
  public static method operator +(a: Tag, n: int): int => a.n.Length + n;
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
        total := total + (s + 3);
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
