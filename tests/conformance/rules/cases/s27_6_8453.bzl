//! case: s27_6_8453
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable T choice receiver matches the call per position
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 7.4, 14.2
//! expect: run
//! output: pA lAlA dA
//!   pBx3 lBx3lBx3 dBx3
//!   null null null
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The reference forms the member on the narrowed value exactly as the call does, in a local, a lambda capture and a direct argument, and, in the class case, a narrowing by `<>`. A null receiver takes the null branch in every position.
module Conf;
// trace: Ch.A.Get(s) = s + "A" gives pA, lAlA and dA; Ch.B(3,"x").Get(s) = s + "B" + "x" + "3" gives pBx3, lBx3lBx3 and dBx3. A null receiver gives null in all three.
public interface IA
  method Get(s: string): string;
end IA;
public choice Ch: IA
  A,
  B(n: int, t: string);
  public method Get(s: string): string => (case this of A => s + "A", B(n, t) => s + "B" + t + n.ToString());
end Ch;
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
    var c1: Ch? := Ch.A;
    Console.WriteLine(All<Ch>(c1));
    var c2: Ch? := Ch.B(3, "x");
    Console.WriteLine(All<Ch>(c2));
    var cn: Ch? := null;
    Console.WriteLine(All<Ch>(cn));
  end Main;
end Prog;
