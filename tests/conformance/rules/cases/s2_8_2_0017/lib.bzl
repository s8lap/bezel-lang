module Libf;

public interface IMapf
  method Mapf<U>(x: U): U;
end IMapf;

public class Identf: IMapf
  public constructor()
  end constructor;

  public method Mapf<U>(x: U): U
    return x;
  end Mapf;
end Identf;
