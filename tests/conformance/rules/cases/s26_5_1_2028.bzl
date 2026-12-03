//! case: s26_5_1_2028
//! doc: spec
//! section: 26.5.1
//! title: a member only an INumber-filtered block declares is not found on Array of unconstrained T
//! rule: with block-level `where` clauses satisfied by the arguments inferred from the receiver
//! cites: 26.5.1, 26.5
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from the #10197 review (rev-c69, probe h8). The call site passes Array<int>, but the body is checked once, under T's constraints (none).
module Conf;

import System;
import System.Collections.Generic;

extension Array<E> where E: INumber<E>
  public method OnlyNum(): string return "n"; end OnlyNum;
end extension;

public class Probe
  public static method H<T>(xs: Array<T>): string
    return xs.OnlyNum();
  end H;
end Probe;

public class Program
  public static method Main()
    var b: Array<int> := [1];
    Console.WriteLine(Probe.H(b));
  end Main;
end Program;
