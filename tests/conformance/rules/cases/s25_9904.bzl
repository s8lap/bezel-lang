//! case: s25_9904
//! doc: spec
//! section: 25
//! title: a generic record operator that returns its left operand yields a value that survives its
//!   scope
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25.1, 28.3, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9368 review (r43-rev-m223-9368-ff, probe generic). The generic-record
//!   twin of s25_9900. The stored class field's own string leak (open #4277/#9359) is outside this
//!   oracle, which compares stdout only; the UAF is what this row pins.
module Conf;

public record Box<T>(n: T)
  public static method operator +(a: Box<T>, b: Box<T>): Box<T> => a;
end Box;

public class Holder
  public _f: Box<string> := new Box<string>("");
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
        var s := new Box<string>("p" + (i + 1000).ToString());
        var t := new Box<string>("q" + (i + 2000).ToString());
        h._f := s + t;
      end;
      total := total + h.ReadF() + Store.ReadG();
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
