//! case: s26_5_1_2017
//! doc: spec
//! section: 26.5.1
//! title: an Array<string> receiver fails an INumber filter, so the IEnumerable block is the candidate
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
    var xs: Array<string> := ["ab"];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
