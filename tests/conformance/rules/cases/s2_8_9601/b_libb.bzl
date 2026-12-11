module LibB;
public class Box<T>
  public _v: T;
  public _n: int;
  public constructor(v: T) _v := v; _n := 42; end constructor;
  public method Val(): int => _n;
end Box;
