//! case: s12_10_9604
//! doc: spec
//! section: 12.10
//! title: generic interfaces IA, IB and IC extending one another in a ring are an inheritance
//!   cycle
//! rule: A type may not, directly or transitively, list itself among its base types
//! cites: 12.10, 11.2
//! expect: reject
//! diagnostic: circular inheritance
//! notes: Harvested from rev-m111 (s12_10_three_generic_interfaces_cycle_member_use_reject).
//!   Reject: the cycle is the single error ground.
module Conf;
// trace: IA<T> extends IB<T>, IB<T> extends IC<T>, IC<T> extends IA<T>: a chain returning to its
//   start, so a compile error. The Nope call was dropped.
public interface IA<T>: IB<T>  method Get(v: T): int;  end IA;
public interface IB<T>: IC<T>  method Put(v: T): int;  end IB;
public interface IC<T>: IA<T>  method Cap(v: T): int;  end IC;
public class Prog
  public static method Use(a: IA<int>): int
    return a.Get(1) + a.Put(2) + a.Cap(3);
  end Use;
  public static method Main()
    Console.WriteLine(1);
  end Main;
end Prog;
