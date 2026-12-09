module L;
public class Thing
  public id: int := 5;
end Thing;
public static class U
  public static method Id<X>(x: X?): X? return x; end Id;
  public static method Or<X>(a: X?, b: X): X return a ?? b; end Or;
  public static method IsNull<X>(a: X?): bool return a = null; end IsNull;
end U;
public interface IGet method Get(): int; end IGet;
public class W<T>: IGet
  public pre: int := 7;
  public v: T?;
  public post: int := 21;
  public method Get(): int return post; end Get;
  public method Set(x: T?) v := x; end Set;
  public method Has(): bool return v <> null; end Has;
end W;
