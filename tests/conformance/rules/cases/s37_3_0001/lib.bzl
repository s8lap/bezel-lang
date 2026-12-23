module Lib;
import System;
import System.Collections.Generic;
public class I
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class C
  public static method MakeA(): owned OwningArray<I> => [new I()];
end C;
