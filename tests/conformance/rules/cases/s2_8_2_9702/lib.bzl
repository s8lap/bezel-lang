module Lib;
public class G
  public static method Rev<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return g(f(x));
  end Rev;
  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Fwd;
end G;
