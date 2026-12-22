//! case: s30_14_9972
//! doc: spec
//! section: 30.14
//! title: a generic record over a sendable value type parameter is sendable in a generic method
//! rule: a record is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 3.6, 14.2
//! expect: run
//! output: 7
//! issue: 9982
//! notes: Both constraints are needed (14.2, an argument that contains a type parameter): sendable
//!   alone admits a sealed class, and Box over a class holds a borrow. Adapted from the rv-9982
//!   review (probe a22).
module Conf;
public record Box<T>(Value: T);

public class C
  public static method Need<X>(x: X): int where X: sendable => 7;
  public static method Fw<W>(x: W): int where W: sendable, value => Need(new Box<W>(x));
  public static method Main(): int
    Console.WriteLine(Fw<int>(1));
    return 0;
  end Main;
end C;
