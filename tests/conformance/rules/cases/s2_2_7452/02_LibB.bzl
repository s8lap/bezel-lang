module LibB;
public class Box<T>
  public constructor(v: T)
  end constructor;
  public method Val(): int
    return 5;
  end Val;
  public static method Id(x: int): int
    return x + 1;
  end Id;
end Box;
public interface IFoo<T>
  method Foo(): int;
end IFoo;
