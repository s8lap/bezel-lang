//! case: s22_6_9603
//! doc: spec
//! section: 22.6
//! title: a byte argument against bounds IA<long> and IA<int> is ambiguous because both need a
//!   conversion
//! rule: two candidates that both require an implicit conversion at the same position are
//!   **equally ranked** there, regardless of which conversion each uses.
//! cites: 22.6, 14.2, 5.1
//! expect: reject
//! diagnostic: ambiguous
//! notes: Harvested from rev-m61-ff2 (probe a7_int_long_tie; #10112). The single error site is
//!   e.Get(b); e.Get(5) and e.Get(5L) are exact matches and the concrete calls in Main are
//!   exact.
module Conf;
// trace: The argument b has static type byte. For IA<long>.Get(long) byte widens to long, for
//   IA<int>.Get(int) byte widens to int: both candidates require an implicit conversion at the
//   one position, so they are equally ranked and the call is ambiguous: a compile error at
//   e.Get(b).
public interface IA<T>  method Get(v: T): string;  end IA;
public class Impl: IA<int>, IA<long>
  public constructor() end constructor;
  public method Get(v: int): string return "int"; end Get;
  public method Get(v: long): string return "long"; end Get;
end Impl;
public class Prog
  static method D<E>(e: E): string where E: IA<long>, IA<int>
    var b: byte := 3;
    return e.Get(5) + "," + e.Get(5L) + "," + e.Get(b);
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a) + "|" + a.Get(5) + "," + a.Get(5L));
  end Main;
end Prog;
