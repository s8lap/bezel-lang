//! case: s12_1_9968
//! doc: spec
//! section: 12.1
//! title: public and protected virtual members of an imported class are overridden by kind
//! rule: An override matches a base member it can see.
//! cites: 12.1, 13.4
//! expect: run
//! output: 4
//!   2
//!   2
//! notes: rv-10839 probe x01: method, property, generic method and indexer.
module App;
import System;
import Lib;
public class D: Root
  public override method F(): int => 2;
  protected override property P: int => 2;
  public override method G<U>(x: U): int => 2;
  public override property this[i: int]: int => 2;
end D;
public class Program
  public static method Main(): int
    Console.WriteLine((new D().Use()).ToString());
    Console.WriteLine((new D().G("a")).ToString());
    Console.WriteLine((new D()[0]).ToString());
    return 0;
  end Main;
end Program;
