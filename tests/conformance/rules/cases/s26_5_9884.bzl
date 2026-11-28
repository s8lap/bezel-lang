//! case: s26_5_9884
//! doc: spec
//! section: 26.5
//! title: two classes sharing a non-generic base GetEnumerator, with different layouts, reach the
//!   extensions
//! rule: inherited (a base class declares them)
//! cites: 26.5, 14.2
//! expect: run
//! output: 2700
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe
//!   q12_shared_nongeneric_base_two_layouts). §14.2 rule 1 (an inherited implementation counts). C(3)
//!   has Count 3; D(5) has Sum 15; 18 per pass over 150 passes is 2700.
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

public class Big
  public A: int := 1;
end Big;

public class B
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En(_n);
  end GetEnumerator;
end B;

public class C: B, IMine
  private _s: string := "cc";
  public constructor(n: int) base(n); end constructor;
end C;

public class D: B, IMine
  private owned _p: Big := new Big();
  private _x: long := 9L;
  public constructor(n: int) base(n); end constructor;
end D;

public class Program
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 150 do
      using var c: IMine := new C(3);
      using var d: IMine := new D(5);
      t := t + c.Count() + d.Sum();
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
