//! case: s26_5_1_2024
//! doc: spec
//! section: 26.5.1
//! title: an override inheriting INumber and IComparable satisfies two same-head blocks: ambiguous
//! rule: the candidates are equally specific
//! cites: 26.5.1, 26.5, 14.2
//! expect: reject
//! diagnostic: ambiguous
//! notes: Harvested from the #10197 reviews (rev-c69 / rev-c69b); the override or implementation omits its `where` clause.
//!   Twin of s26_5_1_2020: one bound there selects one block; both bounds here satisfy both blocks.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "A"; end Which;
end extension;

extension Array<E> where E: IComparable<E>
  public method Which(): string return "B"; end Which;
end extension;

public class Base
  public virtual method F<T>(xs: Array<T>): string where T: INumber<T>, IComparable<T>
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
