//! case: l4_19_9915
//! doc: stdlib
//! section: 4.19
//! title: a method reference in a generic body carries the FrozenArray requirement to the outer
//!   call
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! notes: G.In<A> is only formed as a value inside D.K<A>, never called by name; D.K<Dog> decides
//!   the requirement. The accepting twin is the chain run at int. Harvested from the #10004
//!   review (probe z_methodref_chain_dog).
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

public class D
  public static method K<A>(): int
    var f := G.In<A>;
    return f();
  end K;
end D;

public class Program
  public static method Main(): int
    Console.WriteLine(D.K<Dog>());
    return 0;
  end Main;
end Program;
