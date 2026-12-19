//! case: s12_1_9206
//! doc: spec
//! section: 12.1
//! title: a widened override reached through a non-generic base's virtual generic method receives the
//!   record
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 14.1
//! expect: run
//! output: dnm
//! issue: 10814
//! notes: Harvested from the #10814 review (rev-m121, probe p16). The generic base VB<T> declares a
//!   virtual M(x: T); E<U> derives from VB<X> and overrides it with a widened `X?` parameter, and a
//!   generic Client<K> reaches the slot through the erased template (§14.1). Here the generic client is
//!   reached through a virtual generic method Go<T2> of a non-generic base (BaseC), overridden in
//!   Holder<T>. Trace: c.Go(b, r) calls Client<R>.Run(b, r), which dispatches to the widened override
//!   with x = r: "dnm".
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
public class BaseC
  public constructor() end constructor;
  public virtual method Go<T2>(b: VB<T2>, x: T2): string => "basego";
end BaseC;

public class Holder<T>: BaseC
  public constructor() end constructor;
  public override method Go<T2>(b: VB<T2>, x: T2): string
    return Client<T2>.Run(b, x);
  end Go;
end Holder;
public class Program
  public static method Main()
    var c: BaseC := new Holder<R>();
    var b: VB<R> := new E<int>();
    var r := new R("nm", 3);
    Console.WriteLine(c.Go(b, r));
  end Main;
end Program;
