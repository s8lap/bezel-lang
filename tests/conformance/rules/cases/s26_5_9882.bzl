//! case: s26_5_9882
//! doc: spec
//! section: 26.5
//! title: a user-interface value via Object, as and a lambda parameter reaches the IEnumerable<int>
//!   extensions
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 12.7, 14.2
//! expect: run
//! output: 4
//!   2100
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe q07_object_lambda_roundtrip). Src
//!   conforms to IMine, so `o as IMine` is non-null (§12.7). Src enumerates 1..4: Count 4, Sum 10, so
//!   the lambda returns 14 per call over 150 calls is 2100.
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
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En(4);
  end GetEnumerator;
end Src;

public class Program
  public static method Main(): int
    using var a := new Src();
    var o: Object := a;
    var m := o as IMine;
    if m is not null then
      Console.WriteLine(m.Count().ToString());
    end;
    var f := lambda(s: IMine): int => s.Count() + s.Sum();
    var i := 0;
    var t := 0;
    while i < 150 do
      t := t + f(a);
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
