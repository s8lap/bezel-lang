module Lib;
import System;
public class Root
  public method F(): int => 1;
  private method Q(): int => 1;
  private z: int := 1;
  public method Use(): int => this.Q() + this.z;
end Root;
