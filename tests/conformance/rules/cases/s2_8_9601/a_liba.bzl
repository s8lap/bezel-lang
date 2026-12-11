module LibA;
public class Box
  public _v: int;
  public constructor(v: int) _v := v; end constructor;
  public method Val(): int => _v;
end Box;
