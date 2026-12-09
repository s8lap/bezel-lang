//! case: s27_6_8457
//! doc: spec
//! section: 27.6
//! title: two method references over a narrowed nullable receiver bound by two interfaces resolve by target
//! rule: If `numbers` has type `Array<int>`, `OrderBy<TKey>` expects a `(int) -> TKey`; the reference `Math.Abs` resolves to the `Math.Abs(int): int` overload.
//! cites: 14.2, 27.6
//! expect: run
//! output: aS515
//! issue: 10052
//! notes: Harvested from the rev-m37 review. The target type selects the overload: the (string) -> string target reaches IA.Get and the (int) -> int target reaches IB.Get, both over a record at T.
module Conf;
// trace: D<R2>: e narrows to R2(5). f: (string) -> string takes the Get(string) overload: "a" + "S" + "5" = aS5. g: (int) -> int takes the Get(int) overload: 10 + 5 = 15. The result is aS5 followed by 15: aS515.
public interface IA
  method Get(s: string): string;
end IA;
public interface IB
  method Get(n: int): int;
end IB;
public record R2(N: int): IA, IB
  public method Get(s: string): string => s + "S" + this.N.ToString();
  public method Get(n: int): int => n + this.N;
end R2;
public class Prog
  static method D<T>(e: T?): string where T: IA, IB
    if e is not null then
      var f: (string) -> string := e.Get;
      var g: (int) -> int := e.Get;
      return f("a") + g(10).ToString();
    end if;
    return "null";
  end D;
  public static method Main()
    var r: R2? := new R2(5);
    Console.WriteLine(D<R2>(r));
  end Main;
end Prog;
