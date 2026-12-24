module Lib;
public interface INumber<T>
  method Tag(): int;
end INumber;
public class Base
  public constructor()
  end constructor;
  public virtual method S<T>(a: Array<T>): int => 0;
  public virtual method S<T>(k: int): int where T: INumber<T> => 0;
end Base;
