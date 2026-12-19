//! case: s12_1_9208
//! doc: spec
//! section: 12.1
//! title: a non-widened override reached through a generic client keeps the exact record
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 14.1
//! expect: run
//! output: dnm
//! issue: 10814
//! notes: Harvested from the #10814 review (rev-m121, probe p08, a control green before and after the
//!   fix). §12.1 admits the widening but does not require it: the override declares exactly the base's
//!   `T` = R, so the virtual slot needs no thunk. Trace: Run(b, r) returns "d" + "nm".
module Conf;

public record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R): string
    return "d" + x.Name;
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
