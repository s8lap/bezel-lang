//! case: s35_12_0006
//! doc: spec
//! section: 35.12
//! title: a generic record over an owning choice is not sendable
//! rule: Owning choices are not directly sendable
//! cites: 35.12, 30.14
//! expect: reject
//! diagnostic: sendable
//! notes: Harvested from the rv-9982 review (probe a30).
module Conf;
public sealed class SK
  public property N: int := 1;
end SK;
public choice Own
  Some(owned K: SK), None;
end Own;
public record Box<T>(Value: T);

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Need2<X>(): int where X: sendable => 7;
  public static method Main(): int
    Console.WriteLine(Need2<Box<Own>>());
    return 0;
  end Main;
end C;
