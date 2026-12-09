module LibA;
public class Box
  public static Count: int := 0;
  private _v: int;
  public constructor(v: int)
    _v := v;
    Box.Count := Box.Count + 1;
  end constructor;
  public static method Make(v: int): owned Box
    return new Box(v);
  end Make;
  public method Val(): int
    return 100 + _v;
  end Val;
end Box;
public interface IFoo
  method Foo(): int;
end IFoo;
