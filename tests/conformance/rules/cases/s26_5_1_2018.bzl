//! case: s26_5_1_2018
//! doc: spec
//! section: 26.5.1
//! title: an Array<string> receiver with only an INumber-filtered block has no candidate: no member
//! rule: the access names no member and is a compile error at the name
//! cites: 26.5, 26.5.1
//! expect: reject
//! diagnostic: no member
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "array-number"; end Which;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<string> := ["ab"];
    Console.WriteLine(xs.Which());
    return 0;
  end Main;
end Program;
