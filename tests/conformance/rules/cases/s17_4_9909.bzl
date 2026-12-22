//! case: s17_4_9909
//! doc: spec
//! section: 17.4
//! title: as yields the view for an interface that the class inherits from a generic base
//! rule: A successful cast yields a non-null borrow narrowable to the target type; a failed cast
//!   yields `null`.
//! cites: 12.7, 5.1
//! expect: run
//! output: 4
//! issue: 10056
//! notes: Pair derives Twice<int>, which implements IEnumerable<int>. The compiler drops the
//!   statement.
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
    Console.WriteLine((s as IEnumerable<int>)?.Sum() ?? -1);
    return 0;
  end Main;
end Program;
