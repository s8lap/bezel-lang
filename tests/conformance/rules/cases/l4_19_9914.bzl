//! case: l4_19_9914
//! doc: stdlib
//! section: 4.19
//! title: a swapped chain admits a class argument that never reaches the FrozenArray element
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: run
//! output: 7
//! notes: The mirror of the rejected case before it: B<int, Dog> calls A<Dog, int>, so only int
//!   reaches FrozenArray and the class argument decides nothing.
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
    Console.WriteLine(D.B<int, Dog>());
    return 0;
  end Main;
end Program;
