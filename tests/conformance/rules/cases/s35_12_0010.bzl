//! case: s35_12_0010
//! doc: spec
//! section: 35.12
//! title: a generic record with a choice field is not sendable when the choice holds a class
//! rule: Borrow-bearing choices are never sendable
//! cites: 35.12, 30.14
//! expect: reject
//! diagnostic: sendable
//! issue: 10879
//! notes: Harvested from the rv-9982 review (probe a21).
module Conf;
public class Klass
  public property N: int := 1;
end Klass;
public record Box<T>(Value: T);
public choice Opt<T>
  Some(V: T), None;
end Opt;
public record RO<T>(V: Opt<T>);

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Main(): int
    using var k := new Klass();
    var b := new RO<Klass>(Opt<Klass>.Some(k));
    Console.WriteLine(Need(b));
    return 0;
  end Main;
end C;
