//! case: s27_6_8455
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable T generic or small record matches the call per position
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 7.4, 14.2
//! expect: run
//! output: p5 l5l5 d5
//!   pbox lboxlbox dbox
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The reference forms the member on the narrowed value exactly as the call does, in a local, a lambda capture and a direct argument, and, in the class case, a narrowing by `<>`. A null receiver takes the null branch in every position.
module Conf;
// trace: Rec1(5).Get(s) = s + "5": p5, l5l5 and d5. Box<int>.Get(s) = s + "box": pbox, lboxlbox and dbox.
public interface IA
  method Get(s: string): string;
end IA;
public record Rec1(N: int): IA
  public method Get(s: string): string return s + this.N.ToString(); end Get;
end Rec1;
public record Box<U>(V: U): IA
  public method Get(s: string): string return s + "box"; end Get;
end Box;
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
    var r1: Rec1? := new Rec1(5);
    Console.WriteLine(All<Rec1>(r1));
    var b: Box<int>? := new Box<int>(4);
    Console.WriteLine(All<Box<int>>(b));
  end Main;
end Prog;
