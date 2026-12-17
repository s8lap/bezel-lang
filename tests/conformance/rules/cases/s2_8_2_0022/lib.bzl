module LDU;

public interface IMapU
  method MapU<U>(x: U): U;
end IMapU;

public class IdentU: IMapU
  public constructor()
  end constructor;

  public method MapU<U>(x: U): U
    return x;
  end MapU;
end IdentU;
