//! case: s30_14_9968
//! doc: spec
//! section: 30.14
//! title: a generic record nested in itself over int is sendable
//! rule: a record is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 3.6, 14.2
//! expect: run
//! output: 7
//! issue: 9982
//! notes: Harvested from the rv-9982 review (probe a10).
module Conf;
public record Box<T>(Value: T);

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Main(): int
    var b := new Box<Box<int>>(new Box<int>(1));
    Console.WriteLine(Need(b));
    return 0;
  end Main;
end C;
