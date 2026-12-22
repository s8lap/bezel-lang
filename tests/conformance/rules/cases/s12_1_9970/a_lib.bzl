module Lib;
import System;
public class Root
  public virtual method F(): int => 1;
  private virtual method P(): int => 1;
  public method Use(): int => this.P();
end Root;
