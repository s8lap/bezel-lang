//! case: s26_5_1_2021
//! doc: spec
//! section: 26.5.1
//! title: an implementer of two equivalent interface methods inherits their shared where set
//! rule: Omitting the `where` clauses is the recommended spelling and means exactly the inherited set
//! cites: 14.2, 26.5.1
//! expect: run
//! output: array-number
//! notes: Harvested from the #10197 reviews (rev-c69 / rev-c69b); the override or implementation omits its `where` clause.
//!   Both interfaces state the same set, so 14.2's no-inherited-set error does not apply.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "array-number"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public interface I1
  method F<T>(xs: Array<T>): string where T: INumber<T>;
end I1;

public interface I2
  method F<T>(xs: Array<T>): string where T: INumber<T>;
end I2;

public class Impl: I1, I2
  public method F<T>(xs: Array<T>): string
    return xs.Which();
  end F;
end Impl;

public class Program
  public static method Main()
    var a: Array<int> := [1];
    using var d := new Impl();
    Console.WriteLine(d.F(a));
  end Main;
end Program;
