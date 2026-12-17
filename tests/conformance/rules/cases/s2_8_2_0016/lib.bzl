module Libe;

public interface IMape
  method Mape<U>(x: U): U;
end IMape;

public class Idente: IMape
  public constructor()
  end constructor;

  public method Mape<U>(x: U): U
    return x;
  end Mape;
end Idente;
