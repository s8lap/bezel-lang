//! case: s26_5_1_2015
//! doc: spec
//! section: 26.5.1
//! title: an Array<Object> receiver fails an INumber filter because Object conforms to no INumber
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.5, 14.2
//! expect: run
//! stdout: enumerable
//! issue: 10175
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "array-number"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<Object> := [new Object()];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
