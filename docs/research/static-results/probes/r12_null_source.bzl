module P;
import System;
public class Res(n: int)
  public property N: int => n;
end Res;
record Hold(R: Res?);
public class Program
  static method Empty(like: Res): Hold => new Hold(null);
  public static method Main(): int
    var h: Hold := new Hold(null);
    do
      using var x := new Res(1);
      h := Empty(x);
    end;
    Console.WriteLine(h.R = null);
    return 0;
  end Main;
end Program;
