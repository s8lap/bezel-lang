//! case: s30_14_9947
//! doc: spec
//! section: 30.14
//! title: a DictionaryEntry of int and DateTime is sendable
//! rule: a record is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 9.7
//! expect: run
//! output: ok
module Conf;

import System;
import System.Collections.Generic;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<DictionaryEntry<int, DateTime>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
