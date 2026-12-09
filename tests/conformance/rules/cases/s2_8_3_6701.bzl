//! case: s2_8_3_6701
//! doc: spec
//! section: 2.8.3
//! title: two instantiations of a generic type keep separate static state
//! rule: a constructed generic type is identified by its generic's identity
//!   plus the identities of its arguments
//! cites: 2.8.3, 22.12
//! expect: run
//! output: 2 1 inner
//! issue: 10445
//! notes: Harvested from the rev-m26-ff1 review (#10445).
module M;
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
  public static method Main()
    _ := Reg<int>.Bump();
    _ := Reg<int>.Bump();
    _ := Reg<string>.Bump();
    Console.WriteLine($"{Reg<int>.count} {Reg<string>.count} {Outer<int>.Inner<string>.Tag()}");
  end Main;
end Program;
