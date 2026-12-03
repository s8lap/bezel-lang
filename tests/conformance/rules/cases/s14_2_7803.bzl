//! case: s14_2_7803
//! doc: spec
//! section: 14.2
//! title: a bound U with two interface bounds lets a T: U value call both members (#10134)
//! rule: `T` conforms to every interface that `U`'s own constraints guarantee
//! cites: 14.2
//! expect: run
//! stdout: 16
module Conf;

public interface IA method A(): int; end IA;
public interface IB method B(): int; end IB;
public class Sq: IA, IB
  public constructor() end constructor;
  public method A(): int return 7; end A;
  public method B(): int return 9; end B;
end Sq;

public static class G<U> where U: IA, IB
  public static method Take(n: int): int return n; end Take;
  public static method F<T>(v: T): int where T: U
    return Take(v.A()) + Take(v.B());
  end F;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G<Sq>.F(new Sq()));
  end Main;
end Program;
