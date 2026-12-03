//! case: s14_2_9998
//! doc: spec
//! section: 14.2
//! title: an override omitting its where clause inherits INumber and selects the INumber block
//! rule: Omitting the `where` clauses is the recommended spelling and means exactly the inherited set
//! cites: 14.2, 26.5.1
//! expect: run
//! output: array-number
//! notes: Harvested from the #10197 reviews (rev-c69 / rev-c69b); the override or implementation omits its `where` clause.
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

public class Der: Base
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
