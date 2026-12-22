//! case: s30_14_9953
//! doc: spec
//! section: 30.14
//! title: a Range<char> is sendable
//! rule: `DateTime`, `TimeSpan`, `DateOnly`, `TimeOnly`, `Guid` and `Range<T>` hold primitives and enums only and are sendable
//! cites: 30.14, 9.8
//! expect: run
//! output: ok
module Conf;

import System;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<Range<char>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
