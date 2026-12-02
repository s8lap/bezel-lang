//! case: s26_5_1_2011
//! doc: spec
//! section: 26.5.1
//! title: an Array<char> receiver satisfies an ISteppable filter, so the Array block outranks IEnumerable
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.5, 14.2
//! expect: run
//! stdout: array-step
//! issue: 10175
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: ISteppable<E>
  public method Which(): string return "array-step"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<char> := ['a'];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
