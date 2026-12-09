module L;
public record Pt(X: int, Y: int);
public class Thing
  public id: int := 5;
end Thing;
public enum Color
  Red,
  Green;
end Color;
public class Holder
  public pre: int := 7;
  public owned t: Thing?;
  public p: Pt?;
  public c: Color?;
  public i: int?;
  public s: string?;
  public post: int := 21;
  public method SetT(v: owned Thing?) t := v; end SetT;
  public method GetT(): Thing? return t; end GetT;
  public method GetP(): Pt? return p; end GetP;
end Holder;
public class GH<T>
  public pre: int := 7;
  public owned t: Thing?;
  public p: Pt?;
  public c: Color?;
  public v: T?;
  public post: int := 21;
  public method GetT(): Thing? return t; end GetT;
  public method GetP(): Pt? return p; end GetP;
  public method SetT(x: owned Thing?) t := x; end SetT;
end GH;
