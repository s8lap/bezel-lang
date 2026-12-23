//! case: s29_2_9945
//! doc: spec
//! section: 29.2
//! title: yield return of a narrowed nullable local in an owning iterator hands the value over once
//! rule: the declared return type is the announcement
//! cites: 7.4, 36.4
//! expect: run
//! output: 1
//!   end
//! issue: 11270
//! notes: issue 11270
module Conf;
import System;
import System.Collections.Generic;
public class Program
  static method Y(): IOwningEnumerable<Array<int>>
    using var a: Array<int> := [1];
    var c: Array<int>? := a.ToArray();
    if c <> null then yield return c; end;
  end Y;
  public static method Main(): int
    for var x in Y() do Console.WriteLine(x.Count); end;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
