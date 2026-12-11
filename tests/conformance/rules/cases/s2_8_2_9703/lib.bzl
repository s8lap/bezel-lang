module Lib2;
public class U
  public static method Apply<T>(x: T, f: (T) -> T): T
    return f(x);
  end Apply;
  public static method Fold<T, A>(x: T, seed: A, f: (A, T) -> A): A
    return f(seed, x);
  end Fold;
  public static method Pipe<T, R>(x: T, f: (T) -> R): R
    return f(x);
  end Pipe;
  public static method Two<T, R, S>(x: T, f: (T) -> R, g: (R) -> S): S
    return g(f(x));
  end Two;
  public static method Opt<T>(x: T, f: (T) -> T, k: int := 2): T
    return f(x);
  end Opt;
  public static method TryIt<T>(x: T, f: (T) -> bool, out ok: bool): T
    ok := f(x);
    return x;
  end TryIt;
  public static method Nest<T, R>(x: T, f: (T) -> (() -> R)): R
    return f(x)();
  end Nest;
end U;
public class Gen<T>
  public Held: T;
  public constructor(h: T)
    Held := h;
  end constructor;
  public method Using<R>(f: (T) -> R): R
    return f(Held);
  end Using;
  public method Chain<R, S>(f: (T) -> R, g: (R) -> S): S
    return g(f(Held));
  end Chain;
end Gen;
