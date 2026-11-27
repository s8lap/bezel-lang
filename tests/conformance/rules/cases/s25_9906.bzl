//! case: s25_9906
//! doc: spec
//! section: 25
//! title: a user equality operator over a record reads its operands and distinguishes unequal values
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe readonly_cmp; the probe's single
//!   `s = t` test is extended with `s <> t` so the output is nonzero). Operators `=` and `<>` are
//!   overloaded together with Equals and GetHashCode (25.2); the comparison only reads its operands.
module Conf;

public record Tag(n: string)
  public method Equals(other: Tag): bool => n = other.n;
  public method GetHashCode(): int => 1;
  public static method operator <>(a: Tag, b: Tag): bool => a.n <> b.n;
  public static method operator =(a: Tag, b: Tag): bool => a.n = b.n;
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
        if s = t then total := total + 100; end;
        if s <> t then total := total + 1; end;
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
