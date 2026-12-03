//! case: s26_5_1_2023
//! doc: spec
//! section: 26.5.1
//! title: an override inheriting a user-interface bound falls to the IEnumerable block
//! rule: with block-level `where` clauses satisfied by the arguments inferred from the receiver
//! cites: 26.5.1, 14.2
//! expect: run
//! output: enumerable
//! notes: Harvested from the #10197 reviews (rev-c69 / rev-c69b); the override or implementation omits its `where` clause.
//!   The inherited set is T: IA; IA does not extend INumber, so T does not satisfy E: INumber<E>.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "array-number"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public interface IA
end IA;

public record RA: IA
end RA;

public class Base
  public virtual method F<T>(xs: Array<T>): string where T: IA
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
    var b: Array<RA> := [new RA()];
    using var d := new Der();
    Console.WriteLine(d.F(b));
  end Main;
end Program;
