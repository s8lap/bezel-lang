//! case: l4_19_9918
//! doc: stdlib
//! section: 4.19
//! title: a generic class forming a generic type over its parameter is rejected at a class
//!   argument
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! issue: 10892
//! notes: The holder names Box<H>, whose own member names FrozenArray of its parameter. Harvested
//!   from the #10004 review.
module Conf;
import System;
import System.Collections;

public class Dog
end Dog;

public class Box<T>
  public method In(): int
    if false then var z: FrozenArray<T>? := null; end;
    return 7;
  end In;
end Box;

public class Holder<H>
  public method Build(): int
    using var b := new Box<H>();
    return b.In();
  end Build;
end Holder;

public class Program
  public static method Main(): int
    using var h := new Holder<Dog>();
    Console.WriteLine(h.Build());
    return 0;
  end Main;
end Program;
