//! case: s14_2_9629
//! doc: spec
//! section: 14.2
//! title: a where X: IBox<Z> over three renamed parameters differs from the inherited where X:
//!   IBox<Y>
//! rule: A **differing** clause — added, removed, narrowed, or widened relative to the inherited
//!   set — is a compile error naming the inherited constraints
//! cites: 14.2
//! expect: reject
//! diagnostic: must restate an equivalent `where` clause
//! notes: Harvested from rev-m111 (s14_2_iface_where_three_params_wrong_position_reject). Reject:
//!   one implementing method restates a differing clause; the accepting twin follows.
module Conf;
// trace: Inherited, positionally renamed: where X: IBox<Y>. D.M restates where X: IBox<Z>: it
//   names position 3 instead of position 2: a differing clause, a compile error.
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
  method M<A, B, C>(a: A, b: B, c: C): int where A: IBox<B>;
end I;
public class D: I<Num>
  public constructor()
  end constructor;
  public method M<X, Y, Z>(a: X, b: Y, c: Z): int where X: IBox<Z> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
