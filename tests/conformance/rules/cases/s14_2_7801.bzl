//! case: s14_2_7801
//! doc: spec
//! section: 14.2
//! title: a method-level bound chain T: U, U: IA lets a T value call the interface member (#10134)
//! rule: `T` conforms to every interface that `U`'s own constraints guarantee
//! cites: 14.2
//! expect: run
//! stdout: 7
module Conf;

public interface IA method A(): int; end IA;
public interface IB method B(): int; end IB;
public class Sq: IA, IB
  public constructor() end constructor;
  public method A(): int return 7; end A;
  public method B(): int return 9; end B;
end Sq;

public class Program
  public static method Take(n: int): int return n; end Take;
  public static method F<U, T>(v: T): int where U: IA where T: U
    return Take(v.A());
  end F;
  public static method Main()
    Console.WriteLine(F<Sq, Sq>(new Sq()));
  end Main;
end Program;
