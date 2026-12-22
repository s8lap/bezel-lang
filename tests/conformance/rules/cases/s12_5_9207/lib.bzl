module Lib;
import System;
public abstract class Out
  private abstract method F(): int;
  public method Use(): int => this.F();
  public class N<T>: Out
    private override method F(): int => 2;
    public virtual method V(x: T): int => 3;
  end N;
end Out;
