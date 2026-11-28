//! case: s11_2_9672
//! doc: spec
//! section: 11.2
//! title: a private method is not a witness for a generic interface's member
//! rule: A mismatch in any position is a compile error at the implementing class
//! cites: 11.2, 14.2
//! expect: reject
//! diagnostic: public
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe d_generic_priv). C<T> lists IShow<T> and
//!   its only Show(x: T): int is private. The matching rule needs a public member (11.2), and the match
//!   is judged at the declaration with T abstract, so the only way the member differs from the
//!   interface's is its visibility: there is no matching member and the class is rejected. Twin:
//!   s11_2_9673, identical but public.
module Conf;

public interface IShow<T>
  method Show(x: T): int;
end IShow;

public class C<T>: IShow<T>
  private method Show(x: T): int => 0;
end C;

public class Program
  public static method Main()
    Console.WriteLine("compiled");
  end Main;
end Program;
