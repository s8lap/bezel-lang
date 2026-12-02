//! case: s26_5_1_2019
//! doc: spec
//! section: 26.5.1
//! title: an IComparable-filtered Array block and an unfiltered Array block are equally specific at Array<int>
//! rule: nor a stronger `where` clause on the same head makes one candidate more specific than the other
//! cites: 26.5.1, 26.5
//! expect: reject
//! diagnostic: ambiguous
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
    var xs: Array<int> := [1];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
