module M;
import System;
public class Item(n: int)
  public property N: int => n;
end Item;
public interface IMk<T>
  static method Mk(i: Item): owned T;
end IMk;
public record Pair(It: Item): IMk<Pair>
  public static method Mk(i: Item): Pair => new Pair(i);
end Pair;
public class P
  public static method Build<T>(i: Item): owned T where T: IMk<T> => T.Mk(i);
  public static method Main(): int
    using var keep := new Item(1);
    var p := new Pair(keep);
    do
      using var x := new Item(7);
      p := P.Build<Pair>(x);
    end;
    Console.WriteLine(p.It.N);
    return 0;
  end Main;
end P;
