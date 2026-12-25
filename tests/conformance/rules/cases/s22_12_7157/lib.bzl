module Lib;

public class G<T>
  public static c: int := 0;
  public constructor()
    c := c + 1;
  end constructor;
  public method M(): int => c;
  public static method Sg(): int => c;
end G;
