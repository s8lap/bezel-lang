//! case: s2_8_3_7457
//! doc: spec
//! section: 2.8.3
//! title: a generic class's static field is a separate cell per instantiation
//! rule: a constructed generic type is identified by its generic's identity plus the identities of its
//!   arguments
//! cites: 2.8.3, 22.12
//! expect: run
//! stdout: 2 1 inner
//! notes: Harvested from rev-m26 (#10735/#10736 review): Reg<int> and Reg<string> are two types with their
//!   own static counts.
module Conf;

class Reg<T>
  public static count: int := 0;

  public static method Bump(): int
    Reg<T>.count += 1;
    return Reg<T>.count;
  end Bump;
end Reg;

class Outer<A>
  public class Inner<B>
    public static method Tag(): string => "inner";
  end Inner;
end Outer;

class Program
  public static method Main(): int
    Reg<int>.Bump();
    Reg<int>.Bump();
    Reg<string>.Bump();
    Console.WriteLine($"{Reg<int>.count} {Reg<string>.count} {Outer<int>.Inner<string>.Tag()}");
    return 0;
  end Main;
end Program;
