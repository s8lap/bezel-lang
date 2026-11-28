//! case: s14_2_9670
//! doc: spec
//! section: 14.2
//! title: a public method inherited from a base class is a witness for an interface member
//! rule: Implementation may be direct (the class declares the matching members), inherited (a base class declares them), or compiler-generated
//! cites: 14.2, 11.2
//! expect: run
//! stdout: 1
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe a_base_public). The class C lists IShow
//!   and declares nothing; its base B declares the public Show(): int, so C conforms by inheritance (14.2
//!   rule 1). The call through the IShow-typed parameter runs B.Show, which returns 1. Admitting control
//!   for the non-public-witness rejection (s11_2_9674).
module Conf;

public interface IShow
  method Show(): int;
end IShow;

public class B
  public method Show(): int => 1;
end B;

public class C: B, IShow
end C;

public class Program
  public static method Call(s: IShow): int
    return s.Show();
  end Call;

  public static method Main()
    var c := new C();
    Console.WriteLine(Call(c));
  end Main;
end Program;
