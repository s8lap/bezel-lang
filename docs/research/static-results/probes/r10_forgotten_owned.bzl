module P;
import System;
public class Key(n: int)
  public property N: int => n;
end Key;
public class Res(k: Key)
  public N: int := k.N;
end Res;
public class Program
  static method Make(k: Key): Res => new Res(k);
  public static method Main()
    using var k := new Key(7);
    Console.WriteLine(Make(k).N);
  end Main;
end Program;
