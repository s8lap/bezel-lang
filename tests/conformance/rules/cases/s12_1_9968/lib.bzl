module Lib;
import System;
public class Root
  public virtual method F(): int => 1;
  protected virtual property P: int => 1;
  public virtual method G<U>(x: U): int => 1;
  public virtual property this[i: int]: int => 1;
  internal virtual method I(): int => 1;
  public method Use(): int => this.F() + this.P;
  public method UseI(): int => this.I();
end Root;
public interface IThing
  method Thing(): int;
end IThing;
public abstract class Holder: IThing
  public virtual method Thing(): int => 1;
end Holder;
public abstract class Lazy: IThing
  public abstract method Thing(): int;
  public method Call(): int => 5;
end Lazy;
