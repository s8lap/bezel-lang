//! case: l4_19_9913
//! doc: stdlib
//! section: 4.19
//! title: a chain swapping its two type parameters carries the FrozenArray element requirement
//!   through
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! notes: D.B<X, Y> calls D.A<Y, X>, which forms FrozenArray at its second parameter, so B<Dog,
//!   int> puts Dog there although Dog is written first. Accepting twin: the next case passes
//!   int first and Dog second. Harvested from the #10004 review (probe z_chain_swapped_dog).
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
  public static method A<X, Y>(): int
    return G.In<Y>();
  end A;
  public static method B<X, Y>(): int
    return D.A<Y, X>();
  end B;
end D;

public class Program
  public static method Main(): int
    Console.WriteLine(D.B<Dog, int>());
    return 0;
  end Main;
end Program;
