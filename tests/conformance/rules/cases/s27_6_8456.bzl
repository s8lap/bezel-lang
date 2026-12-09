//! case: s27_6_8456
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable T record or choice receiver is captured at formation
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice
//! cites: 7.4, 14.2
//! expect: run
//! output: 1a12|2b34
//!   1Bp1|2A
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The reference is formed over the first receiver and the variable is then reassigned to a second, so the reference must keep the first value.
module Conf;
// trace: D<Rec>: x narrows to Rec(1,"a",2); f is formed over it and captures that value at formation; x is then reassigned to Rec(3,"b",4). f("1") = "1"+"a"+"1"+"2" = 1a12 and x.Get("2") = "2"+"b"+"3"+"4" = 2b34, joined by |. D<Ch>: f over Ch.B(1,"p") gives "1"+"B"+"p"+"1" = 1Bp1; x reassigned to Ch.A gives x.Get("2") = 2A.
public interface IA
  method Get(s: string): string;
end IA;
public record Rec(N: int, S: string, K: int): IA
  public method Get(s: string): string
    return s + this.S + this.N.ToString() + this.K.ToString();
  end Get;
end Rec;
public choice Ch: IA
  A,
  B(n: int, t: string);
  public method Get(s: string): string => (case this of A => s + "A", B(n, t) => s + "B" + t + n.ToString());
end Ch;
public class Prog
  static method D<T>(e: T?, e2: T?): string where T: IA
    var x: T? := e;
    if x is not null then
      var f: (string) -> string := x.Get;
      x := e2;
      if x is not null then
        return f("1") + "|" + x.Get("2");
      end if;
    end if;
    return "null";
  end D;
  public static method Main()
    var a: Rec? := new Rec(1, "a", 2);
    var b: Rec? := new Rec(3, "b", 4);
    Console.WriteLine(D<Rec>(a, b));
    var c: Ch? := Ch.B(1, "p");
    var d: Ch? := Ch.A;
    Console.WriteLine(D<Ch>(c, d));
  end Main;
end Prog;
