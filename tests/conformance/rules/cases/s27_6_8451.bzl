//! case: s27_6_8451
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable T class receiver agrees with the call in each position
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 7.4, 14.2
//! expect: run
//! output: p! l!l! d! z!
//!   null null null null
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The reference forms the member on the narrowed value exactly as the call does, in a local, a lambda capture and a direct argument, and, in the class case, a narrowing by `<>`. A null receiver takes the null branch in every position.
module Conf;
// trace: Impl("!"): the four positions give p!, the lambda applies the reference twice so l!l!, d!, z!, joined by single spaces. A null receiver gives null in each of the four.
public interface IA
  method Get(s: string): string;
end IA;
public class Impl: IA
  private tag: string;
  public constructor(t: string) this.tag := t; end constructor;
  public method Get(s: string): string return s + this.tag; end Get;
end Impl;
public class Prog
  static method Apply(f: (string) -> string, s: string): string
    return f(s);
  end Apply;
  static method Loc<T>(e: T?): string where T: IA
    if e is not null then var f: (string) -> string := e.Get; return f("p"); end if;
    return "null";
  end Loc;
  static method Lam<T>(e: T?): string where T: IA
    if e is not null then
      var f: (string) -> string := e.Get;
      var g := lambda(s: string): string => f(s) + f(s);
      return g("l");
    end if;
    return "null";
  end Lam;
  static method Direct<T>(e: T?): string where T: IA
    if e is not null then return Apply(e.Get, "d"); end if;
    return "null";
  end Direct;
  static method Ne<T>(e: T?): string where T: IA
    if e <> null then var f: (string) -> string := e.Get; return f("z"); end if;
    return "null";
  end Ne;
  static method All<T>(e: T?): string where T: IA
    return Loc<T>(e) + " " + Lam<T>(e) + " " + Direct<T>(e) + " " + Ne<T>(e);
  end All;
  public static method Main()
    using var a := new Impl("!");
    var a2: Impl? := a;
    Console.WriteLine(All<Impl>(a2));
    var n: Impl? := null;
    Console.WriteLine(All<Impl>(n));
  end Main;
end Prog;
