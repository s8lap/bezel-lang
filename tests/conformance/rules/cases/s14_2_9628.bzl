//! case: s14_2_9628
//! doc: spec
//! section: 14.2
//! title: three method type parameters renamed positionally restate the inherited where X: IBox<Y>
//! rule: the inherited set is read under the implemented interface's or overridden base's
//!   substitution, its method type parameters renamed positionally
//! cites: 14.2
//! expect: run
//! stdout: 1
//! notes: Harvested from rev-m111 (s14_2_iface_where_three_params_renamed_admit).
module Conf;
// trace: I<Num>.M<A,B,C> where A: IBox<B>; D.M<X,Y,Z> restating where X: IBox<Y> is the positional
//   renaming: equivalent, admitted. Prints 1.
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
  public method M<X, Y, Z>(a: X, b: Y, c: Z): int where X: IBox<Y> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D();
    Console.WriteLine(1);
    return 0;
  end Main;
end Prog;
