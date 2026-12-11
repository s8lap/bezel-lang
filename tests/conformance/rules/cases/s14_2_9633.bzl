//! case: s14_2_9633
//! doc: spec
//! section: 14.2
//! title: a clause restated as the positional rename of the set read through J<Num> is admitted
//! rule: the inherited set is read under the implemented interface's or overridden base's
//!   substitution, its method type parameters renamed positionally
//! cites: 14.2, 11.2
//! expect: run
//! stdout: 1
//! notes: Harvested from rev-m111 (s14_2_iface_where_via_inherited_interface_swap_admit). Twin of
//!   the via-J differing reject.
module Conf;
// trace: D: J<Num> and J<V>: I<V>: D.M<R,S> restates where R: IBox<S>, the inherited where S:
//   IBox<R> renamed positionally: equivalent, admitted. Prints 1.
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
  public method M<R, S>(a: R, b: S): int where R: IBox<S> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
