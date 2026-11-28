//! case: s26_5_9880
//! doc: spec
//! section: 26.5
//! title: a class inheriting GetEnumerator from the implementing class reaches the IEnumerable<int>
//!   extensions
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 14.2
//! expect: run
//! output: 5
//!   15
//!   3
//!   6
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe q01_subclass_inherits). Sub inherits
//!   Src's GetEnumerator (§14.2 rule 1: a class that inherits from a class which conforms to I
//!   conforms to I), so the §26.5 step-2 search for extension blocks on implemented interfaces
//!   reaches IEnumerable<int>'s Count and Sum. Sub(5) enumerates 1..5 (Count 5, Sum 15); Src(3)
//!   enumerates 1..3 (Count 3, Sum 6).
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

public class Src: IMine
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En(_n);
  end GetEnumerator;
end Src;

public class Big
  public A: int := 1;
end Big;

public class Sub: Src
  private owned _pad: Big := new Big();
  private _z: string := "zz";
  public constructor(n: int) base(n); end constructor;
end Sub;

public class Program
  public static method Report(s: IMine)
    Console.WriteLine(s.Count().ToString());
    Console.WriteLine(s.Sum().ToString());
  end Report;

  public static method Main(): int
    var i := 0;
    while i < 150 do
      using var a: IMine := new Sub(5);
      using var b: IMine := new Src(3);
      if i = 0 then Report(a); Report(b); end;
      var c := a.Count() + b.Count();
      i := i + 1;
    end;
    return 0;
  end Main;
end Program;
