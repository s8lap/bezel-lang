//! case: l4_19_9919
//! doc: stdlib
//! section: 4.19
//! title: an extension block method forming FrozenArray of the block parameter is rejected on a
//!   class
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! issue: 10893
//! notes: The type parameter belongs to the extension block, and the call Array<Dog>.Frozen()
//!   instantiates it. Harvested from the #10004 review.
module Conf;
import System;
import System.Collections;

public class Dog
end Dog;

extension Array<T>
  method Frozen(): int
    using var z := FrozenArray<T>.From(this);
    return z.Length;
  end Frozen;
end;

public class Program
  public static method Main(): int
    var a := new Array<Dog>();
    Console.WriteLine(a.Frozen());
    return 0;
  end Main;
end Program;
