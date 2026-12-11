//! case: s14_2_9625
//! doc: spec
//! section: 14.2
//! title: a positional swap of a where S: IComparable<S> clause is the inherited set
//! rule: the inherited set is read under the implemented interface's or overridden base's
//!   substitution, its method type parameters renamed positionally
//! cites: 14.2
//! expect: run
//! stdout: 1
//! notes: Harvested from rev-m111 (s14_2_iface_where_comparable_bound_swap_admit).
module Conf;
// trace: I<Num>.M<S,R> where S: IComparable<S>; D.M<R,S> restating where R: IComparable<R>: the
//   first parameter plays S in both: equivalent, admitted. Prints 1.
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
  public method M<R, S>(a: R, b: S): int where R: IComparable<R> => 2;
end D;
class Prog
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
