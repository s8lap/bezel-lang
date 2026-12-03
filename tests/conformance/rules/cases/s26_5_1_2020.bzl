//! case: s26_5_1_2020
//! doc: spec
//! section: 26.5.1
//! title: an override of an override omitting its where clause carries the root's INumber bound
//! rule: Omitting the `where` clauses is the recommended spelling and means exactly the inherited set
//! cites: 14.2, 26.5.1
//! expect: run
//! output: array-number
//! notes: Harvested from the #10197 reviews (rev-c69 / rev-c69b); the override or implementation omits its `where` clause.
//!   Der overrides Mid.F, which itself omits the clause.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "array-number"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public class Base
  public virtual method F<T>(xs: Array<T>): string where T: INumber<T>
    return "base";
  end F;
end Base;

public class Mid: Base
  public override method F<T>(xs: Array<T>): string
    return "mid";
  end F;
end Mid;

public class Der: Mid
  public override method F<T>(xs: Array<T>): string
    return xs.Which();
  end F;
end Der;

public class Program
  public static method Main()
    var a: Array<int> := [1];
    using var d := new Der();
    Console.WriteLine(d.F(a));
  end Main;
end Program;
