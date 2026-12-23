//! case: s14_6_9990
//! doc: spec
//! section: 14.6
//! title: a generic class whose fields grow its type argument is refused
//! rule: every edge must substitute each type parameter of its target with either a
//!   bare type parameter in scope at the source declaration
//! cites: 14.6
//! expect: reject
//! diagnostic: is substituted with a constructed type containing a type parameter
//! notes: Trace: A<T> names A<Box<T>> and A<A<T>>, which substitute constructed types around T.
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
public record Box<T>(V: T);
public sealed class A<T>
  private owned _n: A<Box<T>>? := null;
  private owned _m: A<A<T>>? := null;
end A;
public class Program
  public static method Main(): int
    Console.WriteLine(S<A<int>>.Ok());
    return 0;
  end Main;
end Program;
