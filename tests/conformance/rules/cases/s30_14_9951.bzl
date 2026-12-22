//! case: s30_14_9951
//! doc: spec
//! section: 30.14
//! title: an inline array of CancellationToken is not sendable
//! rule: `CancellationToken`, a borrow-bearing record, is not sendable
//! cites: 30.14, 15.1
//! expect: reject
//! diagnostic: sendable
module Conf;

import System;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<[2]CancellationToken>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
