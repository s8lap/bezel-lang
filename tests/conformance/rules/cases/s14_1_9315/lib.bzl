module Lib7;

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  protected a_d: double := 2.5;
  public constructor(t: T) a_t := t; end constructor;
end A;

public class LC: A<string>
  public constructor(t: string) base(t); end constructor;
  public property P: string => a_i.ToString() + a_d.ToString();
  public method M(): string => this.a_i.ToString() + base.a_d.ToString();
end LC;
