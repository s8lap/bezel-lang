module L;
public record Pt(X: int, Y: int);
public class Thing
  public id: int := 5;
end Thing;
public enum Color
  Red,
  Green;
end Color;
public interface IV
  method Sum(): int;
end IV;
public class G<T>: IV
  public pre: int := 7;
  public a: T?;
  public mid: long := 9;
  public c: T?;
  public post: int := 21;
  public constructor(v: T)
    a := v;
    c := v;
  end constructor;
  public method Sum(): int return pre + int(mid) + post; end Sum;
  public method GetA(): T? return a; end GetA;
  public method SetC(v: T?) c := v; end SetC;
  public method HasC(): bool return c <> null; end HasC;
  public method HasA(): bool return a <> null; end HasA;
end G;
public static class Fac
  public static method MakeInt(): owned G<int> return new G<int>(11); end MakeInt;
  public static method MakeDouble(): owned G<double> return new G<double>(1.5); end MakeDouble;
  public static method MakeBool(): owned G<bool> return new G<bool>(true); end MakeBool;
  public static method MakeStr(): owned G<string> return new G<string>("hi"); end MakeStr;
end Fac;
public static class Fac2
  public static method MakeLong(): owned G<long> return new G<long>(123456789012L); end MakeLong;
  public static method MakeRec(): owned G<Pt> return new G<Pt>(new Pt(3, 4)); end MakeRec;
end Fac2;
