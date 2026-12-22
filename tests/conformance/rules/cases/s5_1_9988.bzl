//! case: s5_1_9988
//! doc: spec
//! section: 5.1
//! title: the view of an object at a user sequence interface is the object itself
//! rule: A reference conversion of a reference-typed value is representation-preserving — the
//!   same reference viewed at a wider static type
//! cites: 8.4, 17.4
//! expect: run
//! output: True
//!   True
//!   disposed 2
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
public interface ISequence: IEnumerable<int>
end ISequence;
public class Seq: ISequence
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
    var e: ISequence := s;
    Console.WriteLine(e.Equals(s));
    var back := e as Seq;
    Console.WriteLine(back <> null);
    return 0;
  end Main;
end Program;
