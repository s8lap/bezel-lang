//! case: s27_6_6401
//! doc: spec
//! section: 27.6
//! title: a method reference at an interface-typed receiver is formed and invoked
//! rule: Method references work for static methods, instance methods (the instance is
//!   captured at formation — by reference for class- or interface-typed receivers
//! cites: 27.6, 11.2
//! expect: run
//! stdout: 93cd
//! notes: Harvested from the rv-10987 review's harvest list, program L09,
//!   trimmed to the interface and the one class it uses. The receiver i is
//!   interface-typed, so the reference captures it by reference, and the
//!   methods it names are the class Fp's: R returns Pt(1, 2, "c") and Q
//!   returns Pt(y, x.B + 1, x.C + "d"), so the record printed is Pt(9, 3,
//!   "cd").
module M;

public record Pt(A: int, B: long, C: string);

public interface IFp<T>
  method R(): T;
  method Q(x: T, y: int): T;
end IFp;

public class Fp: IFp<Pt>
  public method R(): Pt => new Pt(1, 2L, "c");
  public method Q(x: Pt, y: int): Pt => new Pt(y, x.B + 1L, x.C + "d");
end Fp;

public class Program
  public static method Main()
    using var k := new Fp();
    var i: IFp<Pt> := k;
    var f := i.R;
    var g := i.Q;
    var z := g(f(), 9);
    Console.WriteLine($"{z.A}{z.B}{z.C}");
  end Main;
end Program;
