module P;
import System;
public class Res(n: int)
  public property N: int => n;
end Res;
public class Program
  static method Pick<T>(a: T, b: T): T => b;
  public static method Main(): int
    var x := new Res(1);
    var y := new Res(2);
    var r := Pick(x, y);
    Keep(move y);
    Console.WriteLine(r.N);
    return 0;
  end Main;
  static method Keep(owned r: Res) end Keep;
end Program;
