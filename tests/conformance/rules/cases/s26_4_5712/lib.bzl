module L;
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
  public property Bv: V => this.b;
end Pair;
public record PR<K, V>(a: K, b: V);
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
  public property Pv: T => this.v;
end Box;
