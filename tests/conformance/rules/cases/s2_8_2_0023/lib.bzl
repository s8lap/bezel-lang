module LDI;

public interface IMapI
  method MapI<U>(x: U): U;
end IMapI;

public class IdentI: IMapI
  public constructor()
  end constructor;

  public method MapI<U>(x: U): U
    return x;
  end MapI;
end IdentI;
