module Lib;
public interface IBox<T>
  method Tag(): int;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public method Tag(): int => 5;
end Num;
public class Other: IBox<Other>
  public constructor()
  end constructor;
  public method Tag(): int => 6;
end Other;
public class Base<X>
  public constructor()
  end constructor;
  public virtual method Z<S>(a: S): int where S: IBox<Other> => 5;
end Base;
