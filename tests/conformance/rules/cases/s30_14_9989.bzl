//! case: s30_14_9989
//! doc: spec
//! section: 30.14
//! title: a class argument reaches the plain field only through a permuted instantiation
//! rule: and no non-owned class-typed fields other than Type-typed ones
//! cites: 30.14
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: the rotation puts Klass at V: A? in some P instantiation, a non-owned class field.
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
public sealed class P<A, B, C, D>
  public property V: A? := null;
  private owned _s0: P<B, A, C, D>? := null;
  private owned _s1: P<A, C, B, D>? := null;
  private owned _s2: P<A, B, D, C>? := null;
  private owned _r: P<B, C, D, A>? := null;
end P;
public class Program
  public static method Main(): int
    Console.WriteLine(S<P<int, string, long, Klass>>.Ok());
    return 0;
  end Main;
end Program;
