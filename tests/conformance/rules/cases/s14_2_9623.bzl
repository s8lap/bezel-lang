//! case: s14_2_9623
//! doc: spec
//! section: 14.2
//! title: a base-class method restating the positional swap of the interface where clause matches
//!   I<Num>.M
//! rule: only when its constraint set is equivalent to the interface method's.
//! cites: 14.2, 11.2
//! expect: run
//! stdout: 1
//! notes: Harvested from rev-m111 (s14_2_iface_where_base_class_method_implements_swap_admit).
//!   Twin of the differing reject.
module Conf;
// trace: B.M<R,S> restates where R: IBox<S>; I<Num>.M<S,R> reads positionally as where first:
//   IBox<second>: the sets are equivalent, so B.M matches and D compiles. Main prints 1.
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
  public method M<R, S>(a: R, b: S): int where R: IBox<S> => 2;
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
