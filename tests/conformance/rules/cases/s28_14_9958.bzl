//! case: s28_14_9958
//! doc: spec
//! section: 28.14
//! title: a static factory of a generic class is forwarded by a generic static method
//! rule: So an instance method whose return is `owned` keeps the callback only by a forward that is both
//! cites: 28.14
//! expect: run
//! output: 1
module Conf;

public class Counter
  private _n: int := 0;
  public method Hit() _n := _n + 1; end Hit;
  public method HitI(t: int) _n := _n + 1; end HitI;
  public property N: int => _n;
end Counter;
public class Box<T>
  private scoped _f: ((T) -> ())?;
  public constructor(scoped f: (T) -> ()) _f := f; end constructor;
  public method Go(t: T) _f?(t); end Go;
  public static method Mk(scoped f: (T) -> ()): owned Box<T> => new Box<T>(f);
end Box;
public static class Fx
  public static method Mk2<T>(scoped f: (T) -> ()): owned Box<T> return Box<T>.Mk(f); end Mk2;
end Fx;
public class Program
  public static method Main()
    using var c := new Counter();
    using var b := Fx.Mk2<int>(lambda(x: int) => c.HitI(x));
    b.Go(4);
    Console.WriteLine(c.N);
  end Main;
end Program;
