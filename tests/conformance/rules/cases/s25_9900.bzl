//! case: s25_9900
//! doc: spec
//! section: 25
//! title: an operator that returns its left operand hands the caller a value that survives the
//!   operand's scope
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe same_ret). A user operator is a
//!   public static method (25), so `s + s` is a call whose operands are passed like method arguments;
//!   the body may return an operand. Base: heap-use-after-free of the operand's string payload. Run 200
//!   times; the printed total depends on the returned value still being intact after the block ends.
//!   The stored class field's own string leak (open #4277/#9359) is outside this oracle, which compares
//!   stdout only; the UAF is what this row pins.
module Conf;

public record Tag(n: string)
  public static method operator +(a: Tag, b: Tag): Tag => a;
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
        h._f := s + s;
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
