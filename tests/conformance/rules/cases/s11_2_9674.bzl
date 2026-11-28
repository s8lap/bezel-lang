//! case: s11_2_9674
//! doc: spec
//! section: 11.2
//! title: a protected method is not a witness for an interface member
//! rule: A mismatch in any position is a compile error at the implementing class
//! cites: 11.2, 13.1
//! expect: reject
//! diagnostic: public
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe e_prot). C lists IShow and declares
//!   Show(): int as protected. The matching rule needs a public member (11.2); the one candidate differs
//!   from the interface member only in visibility, so there is no match and the class is rejected. Twin:
//!   s11_2_9675, identical but public.
module Conf;

public interface IShow
  method Show(): int;
end IShow;

public class C: IShow
  protected method Show(): int => 0;
end C;

public class Program
  public static method Main()
    Console.WriteLine("compiled");
  end Main;
end Program;
