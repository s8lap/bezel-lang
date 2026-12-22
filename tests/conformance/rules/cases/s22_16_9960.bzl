//! case: s22_16_9960
//! doc: spec
//! section: 22.16
//! title: a requires clause on an iterator method is a compile error
//! rule: Clauses on iterator methods are rejected
//! cites: 22.16, 29.1
//! expect: reject
//! diagnostic: iterator
//! issue: 11082
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Program
  static method Gen(n: int): IEnumerable<int>
    requires(n > 0)
    yield return n;
  end Gen;
  public static method Main(): int
    for var v in Program.Gen(1) do
      Console.WriteLine(v);
    end for;
    return 0;
  end Main;
end Program;
