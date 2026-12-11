//! case: s14_2_9631
//! doc: spec
//! section: 14.2
//! title: two swapped where clauses with one restated wrongly differ from the inherited set
//! rule: A **differing** clause — added, removed, narrowed, or widened relative to the inherited
//!   set — is a compile error naming the inherited constraints
//! cites: 14.2
//! expect: reject
//! diagnostic: must restate an equivalent `where` clause
//! notes: Harvested from rev-m111 (s14_2_iface_where_two_clauses_swapped_one_wrong_reject).
//!   Reject: one implementing method restates a differing clause; the accepting twin follows.
module Conf;
// trace: Inherited positionally: R: IBox<S> and S: IBox<R>. D.M restates S: IBox<S> and R:
//   IBox<S>: the first constraint on S names S itself, not R: a differing clause, a compile
//   error.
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
  method M<S, R>(a: S, b: R): int where S: IBox<R> where R: IBox<S>;
end I;
public class D: I<Num>
  public constructor()
  end constructor;
  public method M<R, S>(a: R, b: S): int where S: IBox<S> where R: IBox<S> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
