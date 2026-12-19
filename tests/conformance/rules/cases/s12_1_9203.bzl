//! case: s12_1_9203
//! doc: spec
//! section: 12.1
//! title: a widened override reached through a generic client's erased template receives the record
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 22.12, 14.1
//! expect: run
//! output: dnm
//! issue: 10814
//! notes: Harvested from the #10814 review (rev-m121, probe p01). The generic base VB<T> declares a
//!   virtual M(x: T); E<U> derives from VB<X> and overrides it with a widened `X?` parameter, and a
//!   generic Client<K> reaches the slot through the erased template (§14.1). Trace: Client<R>.Run(b, r)
//!   calls b.M(r); b is an E<int>, so the override runs with x = r and returns "d" + "nm".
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
public class Client<K>
  public static method Run(b: VB<K>, x: K): string
    return b.M(x);
  end Run;
end Client;
public class Program
  public static method Main()
    var b: VB<R> := new E<int>();
    var r := new R("nm", 3);
    Console.WriteLine(Client<R>.Run(b, r));
  end Main;
end Program;
