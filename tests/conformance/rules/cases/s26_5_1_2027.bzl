//! case: s26_5_1_2027
//! doc: spec
//! section: 26.5.1
//! title: a class-level where clause satisfies the INumber block for the class parameter only
//! rule: with block-level `where` clauses satisfied by the arguments inferred from the receiver
//! cites: 26.5.1, 14.2
//! expect: run
//! output: array-number
//!   array-number,enumerable
//! notes: Harvested from the #10197 review (rev-c69, probe h3).
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method Which(): string return "array-number"; end Which;
end extension;

extension IEnumerable<E>
  public method Which(): string return "enumerable"; end Which;
end extension;

public class Box<T> where T: INumber<T>
  public method M(xs: Array<T>): string
    return xs.Which();
  end M;

  public method N<U>(xs: Array<T>, ys: Array<U>): string
    return xs.Which() + "," + ys.Which();
  end N;
end Box;

public class Program
  public static method Main()
    var a: Array<int> := [1];
    var b: Array<string> := ["x"];
    using var bx := new Box<int>();
    Console.WriteLine(bx.M(a));
    Console.WriteLine(bx.N(a, b));
  end Main;
end Program;
