//! case: s14_2_9630
//! doc: spec
//! section: 14.2
//! title: two where clauses swapped by position and listed in another order are the inherited set
//! rule: the inherited set is read under the implemented interface's or overridden base's
//!   substitution, its method type parameters renamed positionally
//! cites: 14.2
//! expect: run
//! stdout: 1
//! notes: Harvested from rev-m111 (s14_2_iface_where_two_clauses_swapped_admit). The order-
//!   insensitivity half comes from the clause comparison being "order-insensitively" (same
//!   section).
module Conf;
// trace: I<Num>.M<S,R> where S: IBox<R> where R: IBox<S>. D.M<R,S> restates where S: IBox<R> where
//   R: IBox<S>; renamed positionally the inherited set is where R: IBox<S> where S: IBox<R>:
//   the same two constraints in another order: equivalent, admitted. Prints 1.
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
  public method M<R, S>(a: R, b: S): int where S: IBox<R> where R: IBox<S> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
