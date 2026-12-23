//! case: s14_1_9980
//! doc: spec
//! section: 14.1
//! title: a base constructor passes a field by ref to a static method of its own instantiation
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.3, 22.10
//! expect: run
//! output: 5000000000 2 7 5000000000 2 7
//! issue: 3524
//! notes: Trace: Set writes the argument to v through ref; n becomes 2. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;
import System;
import System.Collections.Generic;
public class B<T>
  public v: T; public n: int := 0; public tail: int := 7;
  public constructor(a: T) v := a; B<T>.Set(ref v, a); n := 2; end constructor;
  public method It(): IEnumerable<T>
    yield return v; yield return v;
  end It;
  public static method Set(ref x: T, y: T) x := y; end Set;
end B;
public class D(s: long): B<long>(s) end D;
public class E: B<long>
  public constructor(s: long) base(s); end constructor;
end E;
public class Program
  public static method Main(): int
    using var d := new D(5000000000L); using var e := new E(5000000000L);
    Console.WriteLine($"{d.v} {d.n} {d.tail} {e.v} {e.n} {e.tail}");
    return 0;
  end Main;
end Program;
