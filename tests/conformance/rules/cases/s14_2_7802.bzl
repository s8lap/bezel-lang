//! case: s14_2_7802
//! doc: spec
//! section: 14.2
//! title: a bound chain mixing method-level and class-level links reaches the interface member
//! rule: `T` conforms to every interface that `U`'s own constraints guarantee
//! cites: 14.2
//! expect: run
//! stdout: 7:7
module Conf;

public interface IA method A(): int; end IA;
public interface IB method B(): int; end IB;
public class Sq: IA, IB
  public constructor() end constructor;
  public method A(): int return 7; end A;
  public method B(): int return 9; end B;
end Sq;

public static class G<U> where U: IA
  public static method Take(n: int): int return n; end Take;
  public static method F<V, T>(v: T): string where V: U where T: V
    return $"{Take(v.A())}:{v.A()}";
  end F;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G<Sq>.F<Sq, Sq>(new Sq()));
  end Main;
end Program;
