//! case: l4_19_9916
//! doc: stdlib
//! section: 4.19
//! title: a generic method chain that freezes its argument works at int and at string
//! rule: `T` is restricted by the compiler to sendable value types and `string`
//! cites: 4.19, 3.6, 14.1
//! expect: run
//! output: 2 1 7
//! notes: The accepting twin of the chain rejections: the same three-step chain and the same
//!   method-reference formation at element types FrozenArray admits (stdlib 4.19). Harvested
//!   from the #10004 review.
module Conf;
import System;
import System.Collections;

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

public class G
  public static method In<T>(): int
    if false then var z: FrozenArray<T>? := null; end;
    return 7;
  end In;
  public static method K<A>(): int
    var f := G.In<A>;
    return f();
  end K;
end G;

public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2];
    var s: Array<string> := ["q"];
    Console.WriteLine($"{C.A(a)} {C.A(s)} {G.K<int>()}");
    return 0;
  end Main;
end Program;
