//! case: s27_6_8454
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable T enum receiver matches the call per position
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 7.4, 14.2
//! expect: run
//! output: pE1 lE1lE1 dE1
//!   null null null
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The reference forms the member on the narrowed value exactly as the call does, in a local, a lambda capture and a direct argument, and, in the class case, a narrowing by `<>`. A null receiver takes the null branch in every position.
module Conf;
// trace: En.Hi has ordinal 1 so Get(s) = s + "E" + "1": pE1, lE1lE1 and dE1. A null receiver gives null in all three.
public interface IA
  method Get(s: string): string;
end IA;
public enum En: IA
  Lo, Hi;
  public method Get(s: string): string => s + "E" + int(this).ToString();
end En;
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
  static method All<T>(e: T?): string where T: IA
    return Loc<T>(e) + " " + Lam<T>(e) + " " + Direct<T>(e);
  end All;
  public static method Main()
    var en: En? := En.Hi;
    Console.WriteLine(All<En>(en));
    var no: En? := null;
    Console.WriteLine(All<En>(no));
  end Main;
end Prog;
