module Lib;

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  public constructor(t: T)
    a_t := t;
  end constructor;
end A;
