//! case: s26_5_1_2013
//! doc: spec
//! section: 26.5.1
//! title: an Array<int> receiver satisfies an INumber<int> filter at the receiver's own element type
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.5, 14.2
//! expect: run
//! stdout: array-num-int
//! issue: 10175
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<int>
  public method Which(): string return "array-num-int"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<int> := [1];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
