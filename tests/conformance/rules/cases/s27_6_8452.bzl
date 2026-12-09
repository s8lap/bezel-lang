//! case: s27_6_8452
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable T record receiver matches the call per position
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 7.4, 14.2
//! expect: run
//! output: pr79 lr79lr79 dr79
//!   null null null
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The reference forms the member on the narrowed value exactly as the call does, in a local, a lambda capture and a direct argument, and, in the class case, a narrowing by `<>`. A null receiver takes the null branch in every position.
module Conf;
// trace: Rec(7,"r",9).Get(s) = s + "r" + "7" + "9", so the three positions give pr79, lr79lr79 (the lambda applies the reference twice) and dr79. A null receiver gives null in all three.
public interface IA
  method Get(s: string): string;
end IA;
public record Rec(N: int, S: string, K: int): IA
  public method Get(s: string): string
    return s + this.S + this.N.ToString() + this.K.ToString();
  end Get;
end Rec;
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
    var r: Rec? := new Rec(7, "r", 9);
    Console.WriteLine(All<Rec>(r));
    var rn: Rec? := null;
    Console.WriteLine(All<Rec>(rn));
  end Main;
end Prog;
