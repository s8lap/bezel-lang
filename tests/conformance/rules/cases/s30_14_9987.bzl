//! case: s30_14_9987
//! doc: spec
//! section: 30.14
//! title: a sendable class whose eight parameters permute through 40320 instantiations
//! rule: Mutually-recursive owned references among sendable classes are admitted;
//!   the property is evaluated coinductively (assume the types under test
//!   sendable, then check the rules).
//! cites: 30.14
//! expect: run
//! output: 7
//! issue: 11091
//! notes: Trace: every instantiation has owned P fields and a plain field over a primitive or string argument.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class Klass
  public property N: int := 0;
end Klass;
public sealed class P<A, B, C, D, E, F, G, H>
  public property V: A? := null;
  private owned _s0: P<B, A, C, D, E, F, G, H>? := null;
  private owned _s1: P<A, C, B, D, E, F, G, H>? := null;
  private owned _s2: P<A, B, D, C, E, F, G, H>? := null;
  private owned _s3: P<A, B, C, E, D, F, G, H>? := null;
  private owned _s4: P<A, B, C, D, F, E, G, H>? := null;
  private owned _s5: P<A, B, C, D, E, G, F, H>? := null;
  private owned _s6: P<A, B, C, D, E, F, H, G>? := null;
  private owned _r: P<B, C, D, E, F, G, H, A>? := null;
end P;
public class Program
  public static method Main(): int
    Console.WriteLine(S<P<int, string, long, bool, byte, char, double, short>>.Ok());
    return 0;
  end Main;
end Program;
