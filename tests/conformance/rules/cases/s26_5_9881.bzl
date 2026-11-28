//! case: s26_5_9881
//! doc: spec
//! section: 26.5
//! title: an interface extending the user interface reaches the IEnumerable<int> extension members
//! rule: that has I in its extension chain
//! cites: 26.5, 14.2
//! expect: run
//! output: 4050
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe q03_derived_iface_only). §14.2 rule
//!   3 (an interface has I in its extension chain when it extends an interface that conforms to I)
//!   with §26.5 step 2. A enumerates 1..6: Count 6, Sum 21, so 27 per pass over 150 passes is 4050.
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

public interface IA: IMine
end IA;

public class A: IA
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En(6);
  end GetEnumerator;
end A;

public class Program
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 150 do
      using var a: IMine := new A();
      t := t + a.Count() + a.Sum();
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
