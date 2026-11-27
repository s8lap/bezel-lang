//! case: s27_6_9951
//! doc: spec
//! section: 27.6
//! title: bound method references over three instantiations of one generic record each read their own receiver
//! rule: by copy for value-shaped receivers — a record, an enum, a copyable choice
//! cites: 27.6, 14.1, 9.1
//! expect: run
//! output: 100
//!   200
//!   300
//!   600
//! notes: Harvested from the #9505 review (r43-rev-m243-9505, p7_two_inst). `Box<string>`, `Box<int>` and
//!   `Box<long>` are three instantiations of one record; a reference to `Key` is formed over each receiver,
//!   and one to `Dbl` over the third. Each reads the K of the receiver it copied: 100, 200, 300, and
//!   Dbl on K = 300 is 600.
module Conf;

public record Box<T>(V: T, K: int)
  public method Key(): int => K;
  public method Dbl(): int => K * 2;
end Box;

public class Program
  public static method Main()
    var a := new Box<string>("v", 100);
    var b := new Box<int>(3, 200);
    var c := new Box<long>(3, 300);
    var f: () -> int := a.Key;
    var g: () -> int := b.Key;
    var h: () -> int := c.Key;
    var d: () -> int := c.Dbl;
    Console.WriteLine(f());
    Console.WriteLine(g());
    Console.WriteLine(h());
    Console.WriteLine(d());
  end Main;
end Program;
