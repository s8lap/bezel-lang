//! case: s22_3_9995
//! doc: spec
//! section: 22.3
//! title: a ref write forwarded by an interface implementation is visible to the caller's closure
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9778 review (r43-rev-c303-9778; producer candidate
//!   ref_interface_impl_forwards_to_writer). ImplRef.W forwards its ref formal to Rf, which assigns.
//!   The call is through the interface type, so the callee is not known statically. Trace: w holds
//!   the lambda returning 9 after the call, 9 * 200 = 1800.
module Conf;

public interface IRef
  method W(ref f: () -> int): int;
end IRef;

public class ImplRef: IRef
  public method W(ref f: () -> int): int
    return Program.Rf(ref f);
  end W;
end ImplRef;

public class Program
  public static method Rf(ref f: () -> int): int
    f := lambda() => 9;
    return f();
  end Rf;

  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var i: IRef := new ImplRef();
    var a := i.W(ref w);
    return w;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
