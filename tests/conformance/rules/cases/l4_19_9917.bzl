//! case: l4_19_9917
//! doc: stdlib
//! section: 4.19
//! title: a generic class passing its parameter to a generic method is rejected at a class
//!   argument
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! issue: 10892
//! notes: Holder<Dog> is rejected wherever it is named whether or not Build is reached; here it is
//!   named and Build is called.
module Conf;
import System;
import System.Collections;

public class Dog
end Dog;

public class G
  public static method In<T>(): int
    if false then var z: FrozenArray<T>? := null; end;
    return 7;
  end In;
end G;

public class Holder<H>
  public method Build(): int
    return G.In<H>();
  end Build;
end Holder;

public class Program
  public static method Main(): int
    using var h := new Holder<Dog>();
    Console.WriteLine(h.Build());
    return 0;
  end Main;
end Program;
