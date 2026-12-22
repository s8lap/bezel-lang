//! case: l4_19_9912
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray<T> formed two generic methods below the call is rejected at the call naming
//!   a class
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! notes: The restriction on T is stdlib 4.19 (sendable value types and string). The chain is A<U>
//!   to B<V> to L<T>, and only the call in Main names a type that decides it. The accepting
//!   twin is the run case that walks the same chain at int and string. Harvested from the
//!   #10004 review (probe c_three_dog).
module Conf;
import System;
import System.Collections;

public class Dog
end Dog;

public class C
  public static method A<U>(a: Array<U>): int
    return C.B(a);
  end A;
  public static method B<V>(a: Array<V>): int
    return C.L<V>(a);
  end B;
  public static method L<T>(a: Array<T>): int
    using var z := FrozenArray<T>.From(a);
    return z.Length;
  end L;
end C;

public class Program
  public static method Main(): int
    var a := new Array<Dog>();
    Console.WriteLine(C.A(a));
    return 0;
  end Main;
end Program;
