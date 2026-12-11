//! case: s14_2_9632
//! doc: spec
//! section: 14.2
//! title: a clause restated differently from the set read through J<Num> inheriting I<V> is a
//!   differing clause
//! rule: A **differing** clause — added, removed, narrowed, or widened relative to the inherited
//!   set — is a compile error naming the inherited constraints
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: must restate an equivalent `where` clause
//! notes: Harvested from rev-m111 (s14_2_iface_where_via_inherited_interface_differing_reject).
//!   Reject: one implementing method restates a differing clause; the accepting twin follows.
module Conf;
// trace: D: J<Num> and J<V>: I<V>, so D.M implements I<Num>.M<S,R> where S: IBox<R>, read
//   positionally as where first: IBox<second>. D.M<R,S> restates where R: IBox<R>: differing, a
//   compile error.
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public interface IMark
  method Mark(): int;
end IMark;
public class Num: IBox<Num>, IMark
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
  public method Mark(): int => 7;
end Num;
public class Wrap<X>
  public constructor()
  end constructor;
end Wrap;

public interface I<U>
  method M<S, R>(a: S, b: R): int where S: IBox<R>;
end I;
public interface J<V>: I<V>
end J;
public class D: J<Num>
  public constructor()
  end constructor;
  public method M<R, S>(a: R, b: S): int where R: IBox<R> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
