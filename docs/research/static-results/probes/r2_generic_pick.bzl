module M;
import System;
class Res(name: string)
  public property Name: string => name;
end Res;
static class P
  public static method Pick<T>(a: T, b: T): T => a;
end P;
class Program
  public static method Main(): int
    using var x := new Res("x");
    using var y := new Res("yy");
    var r := P.Pick(x, y);
    Console.WriteLine(r.Name);
    return 0;
  end Main;
end Program;
