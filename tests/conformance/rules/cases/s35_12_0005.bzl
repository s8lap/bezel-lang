//! case: s35_12_0005
//! doc: spec
//! section: 35.12
//! title: a generic record over a generic choice holding a class is not sendable
//! rule: Borrow-bearing choices are never sendable
//! cites: 35.12, 30.14
//! expect: reject
//! diagnostic: sendable
//! notes: Harvested from the rv-9982 review (probe a20).
module Conf;
public class Klass
  public property N: int := 1;
end Klass;
public record Box<T>(Value: T);
public choice Opt<T>
  Some(V: T), None;
end Opt;

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Main(): int
    using var k := new Klass();
    var b := new Box<Opt<Klass>>(Opt<Klass>.Some(k));
    Console.WriteLine(Need(b));
    return 0;
  end Main;
end C;
