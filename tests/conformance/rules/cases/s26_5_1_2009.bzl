//! case: s26_5_1_2009
//! doc: spec
//! section: 26.5.1
//! title: an Array<bool> receiver takes the IEquatable-filtered Array block over the IEnumerable block
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.5, 14.2
//! expect: run
//! stdout: array-eq
//! issue: 10175
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: IEquatable<E>
  public method Which(): string return "array-eq"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<bool> := [true];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
