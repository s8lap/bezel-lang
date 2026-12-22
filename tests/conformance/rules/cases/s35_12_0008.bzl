//! case: s35_12_0008
//! doc: spec
//! section: 35.12
//! title: a spawn argument cannot be a generic record over a borrow-bearing choice
//! rule: Borrow-bearing choices are never sendable
//! cites: 35.12, 30.14
//! expect: reject
//! diagnostic: sendable
//! notes: Harvested from the rv-9982 review (probe b04).
module Conf;
import System;
public class Klass
  public property N: int := 41;
end Klass;
public choice Ref
  Some(K: Klass), None;
end Ref;
public record Box<T>(Value: T);
public class Worker
  public static method Run(b: Box<Ref>): int => 1;
end Worker;
public class C
  public static async method Main(): Task<int>
    using var k := new Klass();
    using var t := Domain.Spawn(Worker.Run, new Box<Ref>(Ref.Some(k)));
    Console.WriteLine(await t);
    return 0;
  end Main;
end C;
