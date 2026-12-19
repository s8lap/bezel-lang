//! case: s12_1_9204
//! doc: spec
//! section: 12.1
//! title: a long? override of a VB<long> member reached through a generic client receives the long
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 14.1
//! expect: run
//! output: d7
//! issue: 10814
//! notes: Harvested from the #10814 review (rev-m121, probe p05). The generic base VB<T> declares a
//!   virtual M(x: T); E<U> derives from VB<X> and overrides it with a widened `X?` parameter, and a
//!   generic Client<K> reaches the slot through the erased template (§14.1). The long payload is wider
//!   than the 32-bit placeholder. Trace: Run(b, 7) reaches the override with x = 7 and returns "d7".
module Conf;

public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<long>
  public constructor() end constructor;
  public override method M(x: long?): string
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
    var b: VB<long> := new E<int>();
    var x: long := 7;
    Console.WriteLine(Client<long>.Run(b, x));
  end Main;
end Program;
