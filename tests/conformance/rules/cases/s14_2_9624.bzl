//! case: s14_2_9624
//! doc: spec
//! section: 14.2
//! title: a class type parameter S restated inside the method where clause reads as the interface
//!   substitution
//! rule: the inherited set is read under the implemented interface's or overridden base's
//!   substitution, its method type parameters renamed positionally
//! cites: 14.2
//! expect: run
//! stdout: 2
//! notes: Harvested from rev-m111
//!   (s14_2_iface_where_class_param_named_like_interface_method_param_admit).
module Conf;
// trace: I<U>.M<S>(a: S) where S: IBox<U>; D<S>: I<S> so U := S (the class parameter). D.M<R>
//   restating where R: IBox<S> restates IBox<U> with the class S: equivalent, admitted. d is
//   D<Num>; d.M<Num>(new Num()) returns 2; prints 2.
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
  method M<S>(a: S): int where S: IBox<U>;
end I;
public class D<S>: I<S>
  public constructor()
  end constructor;
  public method M<R>(a: R): int where R: IBox<S> => 2;
end D;
class Prog
  public static method Main(): int
    var d := new D<Num>();
    Console.WriteLine(d.M<Num>(new Num()));
    return 0;
  end Main;
end Prog;
