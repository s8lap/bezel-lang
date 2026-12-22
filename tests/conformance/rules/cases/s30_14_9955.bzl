//! case: s30_14_9955
//! doc: spec
//! section: 30.14
//! title: swapped owned fields of Mutex and Semaphore parameters stay sendable
//! rule: the property is evaluated coinductively (assume the types under test sendable, then check the rules)
//! cites: 30.14
//! expect: run
//! output: ok
module Conf;

import System;
import System.Threading;

public sealed class P<A, B>
  public owned V: A? := null;
  public owned Next: P<B, A>? := null;
end P;
public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<P<Mutex, Semaphore>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
