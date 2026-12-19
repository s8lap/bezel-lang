//! case: s12_1_9205
//! doc: spec
//! section: 12.1
//! title: a double? override of a VB<double> member reached through a generic client receives the
//!   double
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 14.1
//! expect: run
//! output: d2.5
//! issue: 10814
//! notes: Harvested from the #10814 review (rev-m121, probe p19). The generic base VB<T> declares a
//!   virtual M(x: T); E<U> derives from VB<X> and overrides it with a widened `X?` parameter, and a
//!   generic Client<K> reaches the slot through the erased template (§14.1). Trace: Run(b, 2.5) reaches
//!   the override with x = 2.5, whose shortest round-trip rendering is 2.5 (stdlib §2.18): "d2.5".
module Conf;

public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<double>
  public constructor() end constructor;
  public override method M(x: double?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.ToString();
  end M;
end E;
public class Client<K>
  public static method Run(b: VB<K>, x: K): string
    return b.M(x);
  end Run;
end Client;
public class Program
  public static method Main()
    var b: VB<double> := new E<int>();
    var x: double := 2.5;
    Console.WriteLine(Client<double>.Run(b, x));
  end Main;
end Program;
