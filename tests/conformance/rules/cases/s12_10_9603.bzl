//! case: s12_10_9603
//! doc: spec
//! section: 12.10
//! title: generic interfaces IA<T>: IB<T> and IB<T>: IA<T> are a cycle even with an implementing
//!   class
//! rule: A type may not, directly or transitively, list itself among its base types
//! cites: 12.10, 11.2
//! expect: reject
//! diagnostic: circular inheritance
//! notes: Harvested from rev-m111
//!   (s12_10_mutual_generic_interfaces_with_implementing_class_reject). Reject: the cycle is
//!   the single error ground.
module Conf;
// trace: IA<T> extends IB<T> and IB<T> extends IA<T>: a cycle, so a compile error whatever class
//   implements IA at int and string.
public interface IA<T>: IB<T>  method Get(v: T): int;  end IA;
public interface IB<T>: IA<T>  method Put(v: T): int;  end IB;
public class Impl: IA<int>, IA<string>
  public constructor() end constructor;
  public method Get(v: int): int return v; end Get;
  public method Get(v: string): int return 2; end Get;
  public method Put(v: int): int return v; end Put;
  public method Put(v: string): int return 2; end Put;
end Impl;
public class Prog
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(1);
  end Main;
end Prog;
