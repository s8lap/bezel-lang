//! case: s30_14_9948
//! doc: spec
//! section: 30.14
//! title: a DictionaryEntry with a class-typed value is not sendable
//! rule: a record is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 9.7
//! expect: reject
//! diagnostic: sendable
module Conf;

import System;
import System.Collections.Generic;
import System.Threading;

public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<DictionaryEntry<int, Array<int>>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
