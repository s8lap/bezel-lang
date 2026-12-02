//! case: s26_5_1_2010
//! doc: spec
//! section: 26.5.1
//! title: at Array<bool> the IComparable-filtered block is dropped and the unfiltered Array block wins
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.5, 14.2
//! expect: run
//! stdout: array-any
//! issue: 10175
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: IComparable<E>
  public method Which(): string return "array-cmp"; end Which;
end extension;

extension Array<E>
  public method Which(): string return "array-any"; end Which;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<bool> := [true];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
