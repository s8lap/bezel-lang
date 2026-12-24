//! case: s30_14_9973
//! doc: spec
//! section: 30.14
//! title: a generic record over a choice with a function payload is not sendable
//! rule: Function-typed values are never sendable
//! cites: 30.14, 35.12
//! expect: reject
//! diagnostic: sendable
//! notes: Harvested from the rv-9982 review (probe a06).
module Conf;
public record Box<T>(Value: T);
public choice Fn
  Some(K: () -> int), None;
end Fn;

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Main(): int
    var b := new Box<Fn>(Fn.Some(lambda() => 1));
    Console.WriteLine(Need(b));
    return 0;
  end Main;
end C;
