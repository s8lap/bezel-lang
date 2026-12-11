//! case: s12_10_9601
//! doc: spec
//! section: 12.10
//! title: generic classes A<T>: B<T> and B<T>: A<T> are an inheritance cycle
//! rule: A type may not, directly or transitively, list itself among its base types
//! cites: 12.10, 11.1
//! expect: reject
//! diagnostic: circular inheritance
//! notes: Harvested from rev-m111 (s12_10_mutual_generic_classes_reject). Reject: the cycle is the
//!   single error ground.
module Conf;
// trace: A lists B<T> as its base class and B lists A<T>: the sequence returns to its start, so
//   each type lists itself among its base types transitively: a compile error. The Nope call
//   was dropped to leave one error ground.
public class A<T>: B<T>
  public constructor() end constructor;
  public method Get(v: T): int return 1; end Get;
end A;
public class B<T>: A<T>
  public constructor() end constructor;
  public method Put(v: T): int return 1; end Put;
end B;
public class Prog
  public static method Main()
    var b := new B<int>();
    Console.WriteLine(b.Get(1) + b.Put(2));
  end Main;
end Prog;
