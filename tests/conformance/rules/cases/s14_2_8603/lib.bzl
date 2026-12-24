module Dep;
public interface IBox<T>
  method Tag(): int;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public method Tag(): int => 5;
end Num;
public interface IQ<T>
  method Z<S>(a: S): int where S: IBox<T>;
end IQ;
