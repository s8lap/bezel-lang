//! case: s29_2_9947
//! doc: spec
//! section: 29.2
//! title: yield return [1, 2] in an owning iterator of Array<int> is admitted
//! rule: The yield transfers ownership through the enumerator to the consumer
//!   on each `MoveNext()`
//! cites: 15.4
//! expect: run
//! stdout: 2
//! issue: 11277
//! notes: issue 11277
module Conf;
import System;
import System.Collections.Generic;
public class Program
  static method Y(): IOwningEnumerable<Array<int>>
    yield return [1, 2];
  end Y;
  public static method Main(): int
    for var x in Y() do Console.WriteLine(x.Count); end;
    return 0;
  end Main;
end Program;
