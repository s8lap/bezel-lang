//! case: s30_14_9949
//! doc: spec
//! section: 30.14
//! title: a Span is not sendable as a type argument
//! rule: Value types are sendable iff they are not borrow-bearing
//! cites: 30.14, 9.7
//! expect: reject
//! diagnostic: sendable
module Conf;

import System;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<Span<int>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
