//! case: s26_5_1_2022
//! doc: spec
//! section: 26.5.1
//! title: an override that omits its where clause may call a member only the satisfied where-block declares
//! rule: Omitting the `where` clauses is the recommended spelling and means exactly the inherited set
//! cites: 14.2, 26.5.1
//! expect: run
//! output: n
//! notes: Harvested from the #10197 reviews (rev-c69 / rev-c69b); the override or implementation omits its `where` clause.
//!   OnlyNum is declared by no other block, so the call resolves only if the INumber block applies.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method OnlyNum(): string return "n"; end OnlyNum;
end extension;

public class Base
  public virtual method F<T>(xs: Array<T>): string where T: INumber<T>
    return "base";
  end F;
end Base;

public class Der: Base
  public override method F<T>(xs: Array<T>): string
    return xs.OnlyNum();
  end F;
end Der;

public class Program
  public static method Main()
    var a: Array<int> := [1];
    using var d := new Der();
    Console.WriteLine(d.F(a));
  end Main;
end Program;
