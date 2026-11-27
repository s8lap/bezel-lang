//! case: s25_9901
//! doc: spec
//! section: 25
//! title: an operator that stores its right operand into a static holder keeps the stored value alive
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 2000
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe same_store). The operator body
//!   writes its second operand into a field of a static Holder and returns the first; the stored
//!   payload must stay readable after the caller's block. Base: heap-use-after-free (the caller's
//!   scope-end release freed the payload the stored copy still named). The stored class field's own
//!   string leak (open #4277/#9359) is outside this oracle, which compares stdout only; the UAF is what
//!   this row pins.
module Conf;

public record Tag(n: string)
  public static method operator +(a: Tag, b: Tag): Tag
    Store.The._f := b;
    return a;
  end operator +;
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
        var z := s + s;
        total := total + z.n.Length;
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
