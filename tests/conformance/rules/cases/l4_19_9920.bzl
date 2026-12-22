//! case: l4_19_9920
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray.From with an inferred element is rejected over a class inside a generic body
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! issue: 10894
//! notes: From(a) infers T from the argument, so the body names no FrozenArray<T> spelling of its
//!   own. Harvested from the #10004 review.
module Conf;
import System;
import System.Collections;

public class Dog
end Dog;

public class G
  public static method Count<T>(a: Array<T>): int
    using var z := FrozenArray.From(a);
    return z.Length;
  end Count;
end G;

public class Program
  public static method Main(): int
    var a := new Array<Dog>();
    Console.WriteLine(G.Count(a));
    return 0;
  end Main;
end Program;
