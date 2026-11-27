//! case: s25_9903
//! doc: spec
//! section: 25
//! title: a choice operator that returns its left operand hands the caller a value that survives its
//!   scope
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe ch_ret). The choice twin of
//!   s25_9900: choices may overload operators (25), and the payload string of the returned case must
//!   stay intact. Base: use-after-free. The stored class field's own string leak (open #4277/#9359) is
//!   outside this oracle, which compares stdout only; the UAF is what this row pins.
module Conf;

public choice Tag
  Num(k: int),
  Named(n: string);

  public static method operator +(a: Tag, b: Tag): Tag => a;
end Tag;

public class Holder
  public _f: Tag := Tag.Num(0);
  public method ReadF(): int => (case _f of Named(n) => n.Length, Num(_) => 0);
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
        var s := Tag.Named("p" + (i + 1000).ToString());
        var t := Tag.Named("q" + (i + 2000).ToString());
        h._f := s + t;
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
