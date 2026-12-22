//! case: s35_12_0009
//! doc: spec
//! section: 35.12
//! title: a record with a borrow-bearing choice field is not sendable
//! rule: Borrow-bearing choices are never sendable
//! cites: 35.12, 30.14
//! expect: reject
//! diagnostic: sendable
//! issue: 10879
//! notes: Harvested from the rv-9982 review (probe a05).
module Conf;
public class Klass
  public property N: int := 1;
end Klass;
public record Box<T>(Value: T);
public choice Ref
  Some(K: Klass), None;
end Ref;
public record RB(Value: Ref);

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Main(): int
    using var k := new Klass();
    var b := new RB(Ref.Some(k));
    Console.WriteLine(Need(b));
    return 0;
  end Main;
end C;
