//! case: s12_1_9207
//! doc: spec
//! section: 12.1
//! title: a widened override called through its own class receives both a record and null
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 14.1
//! expect: run
//! output: dnm
//!   dnull
//! issue: 10814
//! notes: Harvested from the #10814 review (rev-m121, probe p22). The generic base VB<T> declares a
//!   virtual M(x: T); E<U> derives from VB<X> and overrides it with a widened `X?` parameter, and a
//!   generic Client<K> reaches the slot through the erased template (§14.1). Here the caller's static
//!   type is the overriding class E<int> itself. Trace: e.M(r) returns "dnm"; e.M(null) takes the
//!   widened null path and returns "dnull".
module Conf;

public record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.Name;
  end M;
end E;
public class Program
  public static method Main()
    var e: E<int> := new E<int>();
    var r := new R("nm", 3);
    Console.WriteLine(e.M(r));
    Console.WriteLine(e.M(null));
  end Main;
end Program;
