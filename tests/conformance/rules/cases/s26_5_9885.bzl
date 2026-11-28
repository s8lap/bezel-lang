//! case: s26_5_9885
//! doc: spec
//! section: 26.5
//! title: an abstract implementer with one overriding subclass reaches the IEnumerable<int> extensions
//! rule: that inherits from a class which conforms to I
//! cites: 26.5, 14.2
//! expect: run
//! output: 600
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe p04_abstract_impl). C1 enumerates
//!   1..3, so Count is 3 per pass over 200 passes is 600.
module Conf;
import System;
import System.Collections;

public interface IMine: IEnumerable<int>
end IMine;

public class En: IEnumerator<int>
  private _i: int := 0;
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: int => _i;
end En;

public abstract class AB: IMine
  public abstract method GetEnumerator(): owned IEnumerator<int>;
end AB;

public class C1: AB
  public constructor() end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new En(3);
  end GetEnumerator;
end C1;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var a: IMine := new C1();
      acc := acc + a.Count();
    end for;
    Console.WriteLine(acc.ToString());
    return 0;
  end Main;
end Program;
