//! case: s14_2_9626
//! doc: spec
//! section: 14.2
//! title: a swap that bounds R by IComparable<S> differs from the inherited where S:
//!   IComparable<S>
//! rule: A **differing** clause — added, removed, narrowed, or widened relative to the inherited
//!   set — is a compile error naming the inherited constraints
//! cites: 14.2
//! expect: reject
//! diagnostic: must restate an equivalent `where` clause
//! notes: Harvested from rev-m111 (s14_2_iface_where_comparable_bound_wrong_param_reject). Reject:
//!   one implementing method restates a differing clause; the accepting twin follows.
module Conf;
// trace: Inherited set read positionally: first parameter bounded by IComparable of the first
//   parameter. D.M<R,S> restates where R: IComparable<S>: the first parameter bounded by
//   IComparable of the second: a differing clause, a compile error.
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
  method M<S, R>(a: S, b: R): int where S: IComparable<S>;
end I;
public class D: I<Num>
  public constructor()
  end constructor;
  public method M<R, S>(a: R, b: S): int where R: IComparable<S> => 2;
end D;
class Prog
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
