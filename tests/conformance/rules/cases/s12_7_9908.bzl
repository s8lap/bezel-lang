//! case: s12_7_9908
//! doc: spec
//! section: 12.7
//! title: is answers true for a class that inherits IEnumerable<int> from a generic base
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`.
//! cites: 14.1, 5.1
//! expect: run
//! output: 4
//! issue: 10056
//! notes: Pair derives Twice<int>, which implements IEnumerable<int>. The compiler prints none.
module Conf;
import System;
import System.Collections;
public class Counter<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 2 then return false; end if;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end Counter;
public class Twice<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new Counter<T>(_v);
  end GetEnumerator;
end Twice;
public class Pair: Twice<int>
  public constructor(v: int) base(v); end constructor;
end Pair;
public class Program
  public static method Sum(e: IEnumerable<int>): int
    var total := 0;
    for var x in e do
      total := total + x;
    end for;
    return total;
  end Sum;
  public static method Main(): int
    using var s := new Pair(2);
    if s is IEnumerable<int> then
      Console.WriteLine(Sum(s));
    else
      Console.WriteLine("none");
    end if;
    return 0;
  end Main;
end Program;
