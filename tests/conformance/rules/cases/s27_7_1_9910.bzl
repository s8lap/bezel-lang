//! case: s27_7_1_9910
//! doc: spec
//! section: 27.7.1
//! title: closure-returning call operands: static method references compare equal, fresh lambdas do
//!   not, 200x
//! rule: equals every other such reference to `M`
//! cites: 27.7.1, 27.6
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9513 review (r43-rev-m212-9513, probe p5). MkRef() forms a reference to
//!   the static method P on every call, and a reference that captures no receiver equals every other
//!   reference to P: MkRef() = r, Gen(r) = r and MkRef() = MkRef() are true (+1 each, 600 over 200
//!   iterations). Gen(r) <> MkRef() is false (both are P), and two MkGen<int>() calls build two
//!   separate lambdas that are not equal, so neither +1000 nor +100000 is added.
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method MkRef(): (int) -> int => P;
  static method Gen<T>(f: T): T => f;
  static method MkGen<T>(): (T) -> T => lambda(x: T) => x;

  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if MkRef() = r then t := t + 1; end if;
      if Gen(r) = r then t := t + 1; end if;
      if MkRef() = MkRef() then t := t + 1; end if;
      if Gen(r) <> MkRef() then t := t + 1000; end if;
      if MkGen<int>() = MkGen<int>() then t := t + 100000; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
