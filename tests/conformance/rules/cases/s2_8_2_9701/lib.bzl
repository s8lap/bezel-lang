module Lib;
public class G
  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Fwd;
  public static method Id<T>(f: (T) -> T, x: T): T
    return f(x);
  end Id;
end G;
public class Box<T>
  public static method Map<R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Map;
end Box;
