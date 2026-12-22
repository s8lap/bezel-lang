//! case: s35_12_0007
//! doc: spec
//! section: 35.12
//! title: a channel element cannot be a generic record over a borrow-bearing choice
//! rule: Borrow-bearing choices are never sendable
//! cites: 35.12, 30.14, 30.15
//! expect: reject
//! diagnostic: sendable
//! notes: Harvested from the rv-9982 review (probe b05).
module Conf;
import System.Threading;
public class Klass
  public property N: int := 41;
end Klass;
public choice Ref
  Some(K: Klass), None;
end Ref;
public record Box<T>(Value: T);
public class C
  public static method Main(): int
    using var ch := new Channel<Box<Ref>>();
    Console.WriteLine(1);
    return 0;
  end Main;
end C;
