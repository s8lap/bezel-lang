//! case: s26_5_9883
//! doc: spec
//! section: 26.5
//! title: a generic interface extending IEnumerable<T>, one implementer at int, reaches the extension
//!   members
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the
//!   block-level type parameter is inferred from the receiver's type
//! cites: 26.5, 14.1, 14.2
//! expect: run
//! output: 3000
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe q09_generic_iface_single_impl). A
//!   enumerates 1..5: Count 5, Sum 15, so 20 per pass over 150 passes is 3000.
module Conf;
import System;
import System.Collections;

public interface IG<T>: IEnumerable<T>
end IG;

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

public class A: IG<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En(5);
  end GetEnumerator;
end A;

public class Program
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 150 do
      using var g: IG<int> := new A();
      t := t + g.Count() + g.Sum();
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
