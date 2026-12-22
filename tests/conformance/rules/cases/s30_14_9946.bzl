//! case: s30_14_9946
//! doc: spec
//! section: 30.14
//! title: a Shared handle to a FrozenArray of ranges is sendable
//! rule: sendable iff its payload is in [§28.13](#sec-shared-ownership)'s `Shared`-payload synchronized set (`Shared<T>`)
//! cites: 30.14, 28.13
//! expect: run
//! output: ok
module Conf;

import System;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<Shared<FrozenArray<Range<int>>>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
