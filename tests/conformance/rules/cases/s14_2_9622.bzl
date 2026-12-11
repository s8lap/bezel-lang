//! case: s14_2_9622
//! doc: spec
//! section: 14.2
//! title: a base-class method satisfying I<Num>.M with a restated differing where clause is
//!   rejected
//! rule: only when its constraint set is equivalent to the interface method's.
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: must restate an equivalent `where` clause
//! notes: Harvested from rev-m111
//!   (s14_2_iface_where_base_class_method_implements_differing_reject). Reject: one
//!   implementing method restates a differing clause; the accepting twin follows.
module Conf;
// trace: D inherits B.M<R,S> with where R: IBox<R>, and it satisfies I<Num>.M<S,R> whose set, read
//   positionally, is where first: IBox<second>. B.M bounds the first parameter by IBox of
//   itself: the constraint sets are not equivalent, so the inherited member does not match: a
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
public class B
  public constructor()
  end constructor;
  public method M<R, S>(a: R, b: S): int where R: IBox<R> => 2;
end B;
public class D: B, I<Num>
  public constructor()
  end constructor;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
