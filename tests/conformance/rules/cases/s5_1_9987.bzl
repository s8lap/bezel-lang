//! case: s5_1_9987
//! doc: spec
//! section: 5.1
//! title: a borrowed sequence local is re-pointed to another borrow, and both stay usable
//! rule: upcasting a borrow yields a borrow with the same source — a reference conversion never
//!   transfers, discharges, or creates a disposal obligation.
//! cites: 28.8, 28.3
//! expect: run
//! output: 4
//!   6
//!   6
//!   disposed 3
//!   disposed 2
//! issue: 10970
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
public class Seq: IEnumerable<int>
  private _v: int;
  public constructor(v: int) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Counter<int>(_v);
  end GetEnumerator;
  destructor Console.WriteLine("disposed " + _v.ToString()); end destructor;
end Seq;
public class Program
  public static method Sum(e: IEnumerable<int>): int
    var total := 0;
    for var x in e do
      total := total + x;
    end for;
    return total;
  end Sum;
  public static method Main(): int
    using var s := new Seq(2);
    using var t := new Seq(3);
    var e: IEnumerable<int> := s;
    var f: IEnumerable<int> := t;
    Console.WriteLine(Sum(e));
    e := f;
    Console.WriteLine(Sum(e));
    Console.WriteLine(Sum(f));
    return 0;
  end Main;
end Program;
