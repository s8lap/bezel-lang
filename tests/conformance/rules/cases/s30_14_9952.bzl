//! case: s30_14_9952
//! doc: spec
//! section: 30.14
//! title: an inline array of Guid is sendable
//! rule: an inline array ([§15.1](#sec-inline-arrays)) iff its element type is sendable
//! cites: 30.14, 15.1
//! expect: run
//! output: ok
module Conf;

import System;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<[2]Guid>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
