//! case: s29_2_9946
//! doc: spec
//! section: 29.2
//! title: yield return of a collection literal takes the element type of the iterator
//! rule: the declared return type is the announcement
//! cites: 15.4
//! expect: run
//! output: 1
//!   dtor I
//!   end
//! issue: 11277
//! notes: issue 11277
module Conf;
import System;
import System.Collections.Generic;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class Program
  static method Y(): IOwningEnumerable<OwningArray<I>>
    yield return [new I()];
  end Y;
  public static method Main(): int
    for var x in Y() do Console.WriteLine(x.Count); end;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
