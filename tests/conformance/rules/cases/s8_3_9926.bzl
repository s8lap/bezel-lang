//! case: s8_3_9926
//! doc: spec
//! section: 8.3
//! title: the own-typed Equals fills the Object slot beside an invisible private Equals
//! rule: On a class, an `Equals` whose one parameter is the declaring class's own type, `C` or
//!   `C?` (`C` with its own type parameters), is the `Object` slot's implementation
//! cites: 8.3, 12.2
//! expect: run
//! output: True
//! notes: rv-10839 probe s07.
module Conf;
import System;
public class A
  private virtual method Equals(x: int): bool => true;
  public method Use(): bool => this.Equals(1);
end A;
public class B: A
  public override method Equals(other: B?): bool => other <> null;
  public override method GetHashCode(): int => 1;
end B;
public class Program
  public static method Main(): int
    var o: Object := new B();
    Console.WriteLine((o.Equals(new B())).ToString());
    return 0;
  end Main;
end Program;
