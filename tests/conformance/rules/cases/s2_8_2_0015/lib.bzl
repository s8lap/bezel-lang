module Libd;

public interface IMapd
  method Mapd<U>(x: U): U;
end IMapd;

public class Identd: IMapd
  public constructor()
  end constructor;

  public method Mapd<U>(x: U): U
    return x;
  end Mapd;
end Identd;
