module Lib;
import System;

public class G<T>
  public r: string := "";
  public method R(s: string): string
    var g: () -> string := s.ToUpper;
    return g();
  end R;
end G;
