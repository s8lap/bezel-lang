//! case: s14_2_9627
//! doc: spec
//! section: 14.2
//! title: restating where R: IBox<R> for the interface set where S: IBox<U> at U := S is a
//!   differing clause
//! rule: A **differing** clause — added, removed, narrowed, or widened relative to the inherited
//!   set — is a compile error naming the inherited constraints
//! cites: 14.2
//! expect: reject
//! diagnostic: must restate an equivalent `where` clause
//! notes: Harvested from rev-m111 (s14_2_iface_where_restating_own_param_for_class_param_reject).
//!   Reject: one implementing method restates a differing clause; the accepting twin follows.
module Conf;
// trace: I<S> at D<S> gives the inherited set where R: IBox<S> (S the class parameter). D.M<R>
//   restates where R: IBox<R>: the argument is the method parameter, not the class parameter: a
//   differing clause, a compile error.
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>, IComparable<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
  public method CompareTo(o: Num): int => 0;
end Num;
public interface I<U>
  method M<S>(a: S): int where S: IBox<U>;
end I;
public class D<S>: I<S>
  public constructor()
  end constructor;
  public method M<R>(a: R): int where R: IBox<R> => 2;
end D;
class Prog
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
