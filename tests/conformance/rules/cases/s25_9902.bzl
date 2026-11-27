//! case: s25_9902
//! doc: spec
//! section: 25
//! title: an operator that stores its left operand on one branch only keeps the stored value alive
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe branch_store). The consuming
//!   path is conditional: the operator body stores operand a into the static holder only when b's name
//!   is longer than 4, which is true here. Base: use-after-free. The stored class field's own string
//!   leak (open #4277/#9359) is outside this oracle, which compares stdout only; the UAF is what this
//!   row pins.
module Conf;

public record Tag(n: string)
  public static method operator +(a: Tag, b: Tag): Tag
    if b.n.Length > 4 then
      Store.The._f := a;
    end;
    return new Tag("z");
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
        var t := new Tag("q" + (i + 2000).ToString());
        var z := s + t;
        total := total + z.n.Length;
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
