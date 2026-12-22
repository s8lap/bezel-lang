module Lib;
import System;
public abstract class AbsI
  internal abstract method H(): int;
  public method Use(): int => this.H();
end AbsI;
public class DoneI: AbsI
  internal override method H(): int => 4;
end DoneI;
