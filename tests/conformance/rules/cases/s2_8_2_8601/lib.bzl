module Lib;
public class Base<W>
  public V: W;
  public virtual method Get(): W => this.V;
  public constructor(v: W) this.V := v; end constructor;
end Base;
public class D: Base<string>
  public constructor(v: string) base(v); end constructor;
end D;
public class G
  public static method L<T>(x: T): string where T: Base<string> => x.Get();
end G;
